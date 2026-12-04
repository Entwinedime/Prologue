#pragma once

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include <linux/membarrier.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace prologue::ascend {

#ifdef PROLOGUE_OP_MARK_TEST
enum class OpMarkHook : std::uint8_t { BeforeActiveCheck, Admitted };
inline void (*op_mark_hook)(OpMarkHook) = nullptr;
#endif

template <class Owner, class Payload> class TimingOpMarkStore {
public:
    struct Entry {
        const Owner * owner;
        std::unique_ptr<Payload> data;
    };

    struct Slot {
        std::atomic<bool> writing{ false };
        std::vector<Entry> entries;
    };

    static TimingOpMarkStore & instance() {
        // Intentionally leaked so late TLS destructors can retire safely during process teardown.
        static auto * const store = new TimingOpMarkStore();
        return *store;
    }

    void prepare() noexcept {
        std::scoped_lock lock(mutex_);
        const pid_t pid = ::getpid();
        if (membarrier_pid_ == pid) return;
        membarrier_ready_.store(register_membarrier(), std::memory_order_release);
        membarrier_pid_ = pid;
    }

    [[nodiscard]] bool membarrier_ready() const noexcept { return membarrier_ready_.load(std::memory_order_acquire); }

    bool record(const Owner * owner, const std::atomic<bool> & active, std::unique_ptr<Payload> data) {
        if (slot_retired()) [[unlikely]]
            return false;
        auto * const slot = local_slot();

        struct WriteGuard {
            std::atomic<bool> & writing;
            ~WriteGuard() noexcept { writing.store(false, std::memory_order_release); }
        };

        const WriteGuard guard{ slot->writing };
        bool admitted = false;
        if (membarrier_ready_.load(std::memory_order_relaxed)) {
            slot->writing.store(true, std::memory_order_relaxed);
            std::atomic_signal_fence(std::memory_order_seq_cst);
#ifdef PROLOGUE_OP_MARK_TEST
            if (op_mark_hook) op_mark_hook(OpMarkHook::BeforeActiveCheck);
#endif
            admitted = active.load(std::memory_order_relaxed);
        }
        else {
            slot->writing.store(true, std::memory_order_seq_cst);
#ifdef PROLOGUE_OP_MARK_TEST
            if (op_mark_hook) op_mark_hook(OpMarkHook::BeforeActiveCheck);
#endif
            admitted = active.load(std::memory_order_seq_cst);
        }

        if (!admitted) [[unlikely]]
            return false;
#ifdef PROLOGUE_OP_MARK_TEST
        if (op_mark_hook) op_mark_hook(OpMarkHook::Admitted);
#endif
        slot->entries.push_back(Entry{ owner, std::move(data) });
        return true;
    }

    std::vector<std::unique_ptr<Payload>> drain(const Owner * owner) {
        const bool quiesced = membarrier_ready_.load(std::memory_order_acquire) && quiesce_membarrier();
        if (!quiesced) std::atomic_thread_fence(std::memory_order_seq_cst);
        const auto order = quiesced ? std::memory_order_acquire : std::memory_order_seq_cst;

        std::vector<std::unique_ptr<Payload>> out;
        std::scoped_lock lock(mutex_);
        for (Slot * const slot : slots_) {
            // Quiesced membarrier (or seq_cst fallback) pairs with writer admission; acquire pairs with WriteGuard release.
            while (slot->writing.load(order)) std::this_thread::yield();
            extract_from(slot->entries, owner, out);
        }
        extract_from(retired_, owner, out);
        return out;
    }

private:
    static constexpr std::size_t kInitialSlotCapacity = 65'536;

    struct LocalHandle {
        Slot * slot{ nullptr };

        LocalHandle() {
            slot = new Slot();
            slot->entries.reserve(kInitialSlotCapacity);
            TimingOpMarkStore::instance().register_slot(slot);
        }

        ~LocalHandle() {
            slot_retired() = true;
            TimingOpMarkStore::instance().unregister_slot(slot);
            delete slot;
        }
    };

    TimingOpMarkStore() = default;

    static bool & slot_retired() noexcept {
        thread_local bool retired = false;
        return retired;
    }

    static Slot * local_slot() {
        thread_local LocalHandle handle;
        return handle.slot;
    }

    static bool register_membarrier() noexcept {
#ifdef SYS_membarrier
        const int saved = errno;
        const long cmds = ::syscall(SYS_membarrier, MEMBARRIER_CMD_QUERY, 0, 0);
        constexpr long required = MEMBARRIER_CMD_PRIVATE_EXPEDITED | MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED;
        const bool ok = cmds >= 0 && (cmds & required) == required && ::syscall(SYS_membarrier, MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED, 0, 0) == 0;
        errno = saved;
        return ok;
#else
        return false;
#endif
    }

    static bool quiesce_membarrier() noexcept {
#ifdef SYS_membarrier
        const int saved = errno;
        const bool ok = ::syscall(SYS_membarrier, MEMBARRIER_CMD_PRIVATE_EXPEDITED, 0, 0) == 0;
        errno = saved;
        return ok;
#else
        return false;
#endif
    }

    static void extract_from(std::vector<Entry> & src, const Owner * owner, std::vector<std::unique_ptr<Payload>> & out) {
        if (src.empty()) return;
        std::size_t keep = 0;
        for (auto & entry : src) {
            if (entry.owner == owner) { out.push_back(std::move(entry.data)); }
            else {
                if (keep != static_cast<std::size_t>(&entry - src.data())) src[keep] = std::move(entry);
                ++keep;
            }
        }
        src.resize(keep);
    }

    void register_slot(Slot * slot) {
        std::scoped_lock lock(mutex_);
        slots_.push_back(slot);
    }

    void unregister_slot(Slot * slot) {
        std::scoped_lock lock(mutex_);
        slots_.remove(slot);
        for (auto & entry : slot->entries) {
            if (entry.data != nullptr) retired_.push_back(std::move(entry));
        }
        slot->entries.clear();
    }

    std::atomic<bool> membarrier_ready_{ false };
    static_assert(decltype(membarrier_ready_)::is_always_lock_free);
    pid_t membarrier_pid_{ -1 };
    std::mutex mutex_;
    std::list<Slot *> slots_;
    std::vector<Entry> retired_;
};

} // namespace prologue::ascend
