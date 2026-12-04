#include "runtime_timing.hpp"

#include <array>
#include <cstdio>
#include <ctime>
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <linux/membarrier.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "fd.hpp"

namespace prologue::ascend {

std::atomic<Observation> observation{ Observation::Off };

#ifdef PROLOGUE_TIMING_TEST
void (*timing_hook)(TimingHook) = nullptr;
#define TIMING_HOOK(point)                                                                                                                                     \
    if (timing_hook) timing_hook(TimingHook::point)
#else
#define TIMING_HOOK(point) ((void)0)
#endif

namespace {

using Epoch = std::uint64_t;
std::atomic<Epoch> session_epoch{ 0 };
static_assert(decltype(session_epoch)::is_always_lock_free);
std::atomic<bool> membarrier_enabled{ false };
static_assert(decltype(membarrier_enabled)::is_always_lock_free);

constexpr std::size_t kInitialIntervalCapacity = 32'768;
constexpr std::size_t kInitialMarkCapacity = 65'536;

bool register_membarrier() noexcept {
#ifdef SYS_membarrier
    const PreserveErrno preserve;
    const auto supported = syscall(SYS_membarrier, MEMBARRIER_CMD_QUERY, 0, 0);
    constexpr long required = MEMBARRIER_CMD_PRIVATE_EXPEDITED | MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED;
    if (supported < 0 || (supported & required) != required) return false;
    return syscall(SYS_membarrier, MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED, 0, 0) == 0;
#else
    return false;
#endif
}

void quiesce_membarrier() noexcept {
#ifdef SYS_membarrier
    const PreserveErrno preserve;
    if (syscall(SYS_membarrier, MEMBARRIER_CMD_PRIVATE_EXPEDITED, 0, 0) == 0) return;
#endif
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

struct Interval {
    const char * api;
    int result;
    std::uint32_t tasks;
    std::size_t bytes;
    int direction;
    std::uintptr_t source;
    std::int64_t before_ns;
    std::int64_t begin_ns;
    std::int64_t end_ns;
    std::int64_t after_ns;
};

struct QueueMark {
    std::int64_t counter;
    std::int64_t recorded_ns;
};

struct ThreadTimingBuffer {
    const long thread = syscall(SYS_gettid);
    std::atomic<Epoch> busy_epoch{ 0 };
    std::vector<Interval> intervals;
    std::vector<QueueMark> marks;
    bool failed = false;
};

struct Registry {
    std::mutex mutex;
    std::mutex lifecycle;
    std::list<ThreadTimingBuffer> active;
    std::list<ThreadTimingBuffer> retired;
    Epoch last_epoch = 0;
    pid_t membarrier_pid = -1;
};

Registry & registry() {
    // Late TLS destructors can retire after the main thread starts process teardown.
    static auto * const state = new Registry;
    return *state;
}

thread_local bool thread_retired = false;

class Registration {
public:
    Registration() : registry_(registry()) {
        std::list<ThreadTimingBuffer> node(1);
        node.front().intervals.reserve(kInitialIntervalCapacity);
        node.front().marks.reserve(kInitialMarkCapacity);
        std::scoped_lock lock(registry_.mutex);
        position_ = node.begin();
        registry_.active.splice(registry_.active.end(), node);
    }

    ~Registration() {
        thread_retired = true;
        TIMING_HOOK(BeforeRetirement);
        std::scoped_lock lock(registry_.mutex);
        if (position_->intervals.empty() && position_->marks.empty() && !position_->failed) registry_.active.erase(position_);
        else registry_.retired.splice(registry_.retired.end(), registry_.active, position_);
    }

    ThreadTimingBuffer & buffer() const { return *position_; }

private:
    Registry & registry_;
    std::list<ThreadTimingBuffer>::iterator position_;
};

ThreadTimingBuffer & timing_buffer() {
    thread_local Registration registration;
    return registration.buffer();
}

std::atomic<Epoch> registration_failure{ 0 };

std::int64_t now_ns() noexcept {
    const PreserveErrno preserve;
    timespec time{};
    if (clock_gettime(CLOCK_MONOTONIC_RAW, &time) != 0) return 0;
    return static_cast<std::int64_t>(time.tv_sec) * 1'000'000'000 + static_cast<std::int64_t>(time.tv_nsec);
}

template <class Append> void append(Epoch epoch, Append add) noexcept {
    if (session_epoch.load(std::memory_order_relaxed) != epoch || thread_retired) return;
    const PreserveErrno preserve;
    ThreadTimingBuffer * slot;
    try {
        slot = &timing_buffer();
    }
    catch (...) {
        // Only registration can fail before the slot is available to carry the session's error.
        auto failed = registration_failure.load(std::memory_order_relaxed);
        while (failed < epoch && !registration_failure.compare_exchange_weak(failed, epoch, std::memory_order_relaxed)) {}
        return;
    }

    TIMING_HOOK(BeforeAdmission);
    bool admitted = false;
    if (membarrier_enabled.load(std::memory_order_relaxed)) {
        slot->busy_epoch.store(epoch, std::memory_order_relaxed);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        admitted = session_epoch.load(std::memory_order_relaxed) == epoch;
    }
    else {
        slot->busy_epoch.store(epoch, std::memory_order_seq_cst);
        admitted = session_epoch.load(std::memory_order_seq_cst) == epoch;
    }
    if (admitted) {
        TIMING_HOOK(Admitted);
        try {
            add(*slot);
        }
        catch (...) {
            slot->failed = true;
        }
    }
    slot->busy_epoch.store(0, std::memory_order_release);
}

bool publish(int output, int marks, const ThreadTimingBuffer & buffer) noexcept {
    try {
        std::array<char, 640> line{};
        std::string intervals, queue_marks;
        intervals.reserve(buffer.intervals.size() * 256);
        queue_marks.reserve(buffer.marks.size() * 64);
        for (const auto & row : buffer.intervals) {
            std::array<char, 64> source{};
            if (row.source) std::snprintf(source.data(), source.size(), "\"source\":\"%jx\",", static_cast<std::uintmax_t>(row.source));
            const int length = std::snprintf(line.data(),
                                             line.size(),
                                             "{\"api\":\"%s\",\"thread\":%ld,\"result\":%d,\"tasks\":%u,\"bytes\":%zu,\"direction\":%d,"
                                             "%s\"before_raw_ns\":%jd,\"begin_raw_ns\":%jd,\"end_raw_ns\":%jd,\"after_raw_ns\":%jd}\n",
                                             row.api,
                                             buffer.thread,
                                             row.result,
                                             row.tasks,
                                             row.bytes,
                                             row.direction,
                                             source.data(),
                                             static_cast<std::intmax_t>(row.before_ns),
                                             static_cast<std::intmax_t>(row.begin_ns),
                                             static_cast<std::intmax_t>(row.end_ns),
                                             static_cast<std::intmax_t>(row.after_ns));
            if (length < 0 || static_cast<std::size_t>(length) >= line.size()) return false;
            intervals.append(line.data(), static_cast<std::size_t>(length));
        }

        for (const auto & mark : buffer.marks)
            queue_marks += '[' + std::to_string(buffer.thread) + ',' + std::to_string(mark.counter) + ',' + std::to_string(mark.recorded_ns) + "]\n";
        return write_all(output, intervals) && write_all(marks, queue_marks) && !buffer.failed;
    }
    catch (...) {
        return false;
    }
}

} // namespace

RuntimeSample::RuntimeSample(const char * name, bool enabled) noexcept
    : name_(name),
      epoch_(enabled ? session_epoch.load(std::memory_order_acquire) : 0),
      before_(epoch_ ? now_ns() : 0) {}

void RuntimeSample::finish(int result, std::uint32_t tasks, std::size_t bytes, int direction, const void * source) const noexcept {
    if (!epoch_) return;
    const auto end = now_ns();
    append(epoch_, [&](auto & buffer) {
        if (!(before_ && end)) {
            buffer.failed = true;
            return;
        }
        buffer.intervals.push_back({ name_, result, tasks, bytes, direction, reinterpret_cast<std::uintptr_t>(source), before_, before_, end, 0 });
        const auto after = now_ns();
        buffer.intervals.back().after_ns = after;
        if (!after) buffer.failed = true;
    });
}

extern "C" bool prologue_ascend_host_timing_active() noexcept { return session_epoch.load(std::memory_order_relaxed) != 0; }

extern "C" void prologue_ascend_queue_mark_recorded(std::int64_t counter) noexcept {
    const auto epoch = session_epoch.load(std::memory_order_acquire);
    if (!epoch) return;
    append(epoch, [&](auto & buffer) {
        buffer.marks.push_back({ counter, 0 });
        const auto recorded = now_ns();
        buffer.marks.back().recorded_ns = recorded;
        if (!recorded) buffer.failed = true;
    });
}

extern "C" int prologue_runtime_timing_start() noexcept try {
    auto & state = registry();
    std::scoped_lock lock(state.lifecycle);
    if (session_epoch.load(std::memory_order_relaxed) != 0 || state.last_epoch == UINT64_MAX) return -1;
    const auto pid = getpid();
    if (state.membarrier_pid != pid) {
        membarrier_enabled.store(register_membarrier(), std::memory_order_relaxed);
        state.membarrier_pid = pid;
    }
    observation.store(Observation::Timing, std::memory_order_relaxed);
    session_epoch.store(++state.last_epoch, std::memory_order_release);
    return 0;
}
catch (...) {
    return -1;
}

extern "C" int prologue_runtime_timing_stop(const char * path, const char * mark_path) noexcept try {
    auto & state = registry();
    std::scoped_lock lifecycle(state.lifecycle);
    const auto epoch = session_epoch.exchange(0, std::memory_order_seq_cst);
    observation.store(Observation::Off, std::memory_order_relaxed);
    if (!epoch) return -1;

    const bool asymmetric = membarrier_enabled.load(std::memory_order_relaxed);
    if (asymmetric) quiesce_membarrier();

    const UniqueFd output(path ? ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600) : -1);
    const UniqueFd marks(mark_path ? ::open(mark_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600) : -1);
    bool success = output.get() >= 0 && marks.get() >= 0;
    const auto busy_order = asymmetric ? std::memory_order_acquire : std::memory_order_seq_cst;
    {
        std::scoped_lock lock(state.mutex);
        for (auto & buffer : state.active) {
            // Quiesced membarrier (or seq_cst fallback) pairs with writer admission; acquire pairs with release on exit.
            while (buffer.busy_epoch.load(busy_order) == epoch) std::this_thread::yield();
            if (success) success = publish(output.get(), marks.get(), buffer);
            buffer.intervals.clear();
            buffer.marks.clear();
            buffer.failed = false;
        }
        for (const auto & buffer : state.retired) {
            if (success) success = publish(output.get(), marks.get(), buffer);
        }
        state.retired.clear();
    }
    return success && registration_failure.load(std::memory_order_relaxed) != epoch ? 0 : -1;
}
catch (...) {
    return -1;
}

} // namespace prologue::ascend
