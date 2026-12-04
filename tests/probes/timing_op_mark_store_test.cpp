#include "profiler/timing_op_mark_store.hpp"

#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

namespace {

using prologue::ascend::op_mark_hook;
using prologue::ascend::OpMarkHook;
using prologue::ascend::TimingOpMarkStore;

struct OwnerTag {
    int id;
};

struct FallbackOwnerTag {
    int id;
};

struct MarkPayload {
    std::int64_t value;
};

std::barrier rendezvous{ 2 };
thread_local bool pause_here = false;
OpMarkHook pause_at = OpMarkHook::BeforeActiveCheck;

void hook(OpMarkHook point) {
    if (pause_here && point == pause_at) {
        rendezvous.arrive_and_wait();
        rendezvous.arrive_and_wait();
    }
}

void require(bool condition, const char * message) {
    if (!condition) throw std::runtime_error(message);
}

template <class Store, class Owner> void test_before_active_check(Store & store) {
    const Owner owner{ 1 };
    std::atomic<bool> active{ true };
    pause_at = OpMarkHook::BeforeActiveCheck;

    bool recorded = true;
    std::jthread writer([&] {
        pause_here = true;
        recorded = store.record(&owner, active, std::make_unique<MarkPayload>(MarkPayload{ 7 }));
        pause_here = false;
    });
    rendezvous.arrive_and_wait();

    active.store(false, std::memory_order_seq_cst);
    std::vector<std::unique_ptr<MarkPayload>> drained;
    std::jthread drainer([&] { drained = store.drain(&owner); });
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    rendezvous.arrive_and_wait();

    writer.join();
    drainer.join();
    require(!recorded, "writer pausing before active check must reject after stop");
    require(drained.empty(), "rejected mark must not appear in drain");
}

template <class Store, class Owner> void test_admitted_writer_waits_for_release(Store & store) {
    const Owner owner{ 2 };
    std::atomic<bool> active{ true };
    pause_at = OpMarkHook::Admitted;

    bool recorded = false;
    std::jthread writer([&] {
        pause_here = true;
        recorded = store.record(&owner, active, std::make_unique<MarkPayload>(MarkPayload{ 42 }));
        pause_here = false;
    });
    rendezvous.arrive_and_wait();

    active.store(false, std::memory_order_seq_cst);
    std::vector<std::unique_ptr<MarkPayload>> drained;
    std::jthread drainer([&] { drained = store.drain(&owner); });
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    rendezvous.arrive_and_wait();

    writer.join();
    drainer.join();
    require(recorded, "admitted writer must report success");
    require(drained.size() == 1 && drained[0] != nullptr && drained[0]->value == 42, "drain must wait for admitted writer release and observe payload");
}

template <class Store, class Owner> void test_multi_owner_and_retirement(Store & store) {
    const Owner owner_a{ 10 };
    const Owner owner_b{ 20 };
    std::atomic<bool> active{ true };

    {
        std::jthread retiring([&] {
            for (std::int64_t i = 0; i < 16; ++i) {
                require(store.record(&owner_a, active, std::make_unique<MarkPayload>(MarkPayload{ i })), "record owner_a failed");
                require(store.record(&owner_b, active, std::make_unique<MarkPayload>(MarkPayload{ 100 + i })), "record owner_b failed");
            }
        });
    }

    require(store.record(&owner_a, active, std::make_unique<MarkPayload>(MarkPayload{ 999 })), "main record owner_a failed");
    active.store(false, std::memory_order_seq_cst);

    const auto out_a = store.drain(&owner_a);
    const auto out_b = store.drain(&owner_b);
    require(out_a.size() == 17, "owner_a must drain retired and live entries without losing records");
    require(out_b.size() == 16, "owner_b entries must survive owner_a drain intact");
    require(store.drain(&owner_a).empty() && store.drain(&owner_b).empty(), "drained entries must not repeat");
}

template <class Store, class Owner> void test_stress(Store & store) {
    const Owner owner{ 30 };
    std::atomic<bool> active{ false };
    std::barrier windows{ 9 };
    std::vector<std::jthread> workers;

    for (int i = 0; i < 8; ++i) {
        workers.emplace_back([&, i] {
            for (int epoch = 1; epoch <= 8; ++epoch) {
                windows.arrive_and_wait();
                for (int n = 0; n < 100; ++n) {
                    require(store.record(&owner, active, std::make_unique<MarkPayload>(MarkPayload{ epoch * 1'000 + n })), "stress record failed");
                }
                if (i < 4 && epoch == 4) {
                    windows.arrive_and_drop();
                    return;
                }
                windows.arrive_and_wait();
            }
        });
    }

    for (int epoch = 1; epoch <= 8; ++epoch) {
        active.store(true, std::memory_order_release);
        windows.arrive_and_wait();
        windows.arrive_and_wait();
        active.store(false, std::memory_order_seq_cst);
        const auto drained = store.drain(&owner);
        const std::size_t expected = epoch <= 4 ? 800 : 400;
        require(drained.size() == expected, "stress drain count mismatch");
    }
}

void test_fork_reregistration() {
    auto & store = TimingOpMarkStore<OwnerTag, MarkPayload>::instance();
    store.prepare();

    const pid_t child = ::fork();
    require(child >= 0, "fork failed");
    if (child == 0) {
        store.prepare();
        const OwnerTag child_owner{ 99 };
        std::atomic<bool> active{ true };
        const bool ok = store.record(&child_owner, active, std::make_unique<MarkPayload>(MarkPayload{ 123 }));
        active.store(false, std::memory_order_seq_cst);
        const auto drained = store.drain(&child_owner);
        _exit(ok && drained.size() == 1 && drained[0]->value == 123 ? 0 : 1);
    }

    int status = 0;
    require(::waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0, "child process failed after fork re-registration");
}

} // namespace

int main() {
    try {
        // Test fork() before spawning threads in the parent process.
        test_fork_reregistration();

        op_mark_hook = hook;

        // Unprepared store exercises the !membarrier_ready_ Dekker seq_cst fallback path.
        auto & fallback_store = TimingOpMarkStore<FallbackOwnerTag, MarkPayload>::instance();
        require(!fallback_store.membarrier_ready(), "unprepared store must start in fallback mode");
        test_before_active_check<decltype(fallback_store), FallbackOwnerTag>(fallback_store);
        test_admitted_writer_waits_for_release<decltype(fallback_store), FallbackOwnerTag>(fallback_store);
        test_multi_owner_and_retirement<decltype(fallback_store), FallbackOwnerTag>(fallback_store);
        test_stress<decltype(fallback_store), FallbackOwnerTag>(fallback_store);

        // Prepared store exercises the asymmetric SYS_membarrier path on Linux kernels that support it.
        auto & fast_store = TimingOpMarkStore<OwnerTag, MarkPayload>::instance();
        fast_store.prepare();
        test_before_active_check<decltype(fast_store), OwnerTag>(fast_store);
        test_admitted_writer_waits_for_release<decltype(fast_store), OwnerTag>(fast_store);
        test_multi_owner_and_retirement<decltype(fast_store), OwnerTag>(fast_store);
        test_stress<decltype(fast_store), OwnerTag>(fast_store);

        return 0;
    }
    catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
