#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <acl/acl_rt.h>
#include <dlfcn.h>
#include <driver/ascend_hal.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "fd.hpp"
#include "runtime_timing.hpp"

namespace {

using prologue::ascend::Observation;
using prologue::ascend::observation;
using prologue::ascend::PreserveErrno;
using prologue::ascend::RuntimeSample;
using prologue::ascend::UniqueFd;
using prologue::ascend::write_retry;

constexpr char unpublished_directory[] = "";
constinit std::atomic<const char *> runtime_directory{ unpublished_directory };
constinit std::atomic_bool log_failed{ false };

void report_log_failure() noexcept {
    if (!log_failed.exchange(true, std::memory_order_relaxed)) std::fputs("prologue: cannot record native runtime API\n", stderr);
}

constinit std::mutex directory_mutex;

struct LifecycleState {
    pid_t pid = -1;
    std::vector<std::string> records;
    std::unordered_set<const char *> replayed;

    void sync_pid() {
        const auto current = getpid();
        if (pid != current) {
            pid = current;
            records.clear();
            replayed.clear();
        }
    }
};

LifecycleState & lifecycle_state() {
    static auto * const state = new LifecycleState;
    return *state;
}

const char * read_runtime_directory() {
    const char * value = std::getenv("PROLOGUE_NATIVE_RUNTIME_DIR");
    if (!value || !*value) return nullptr;
    // In-flight calls and thread-local logs retain the published address.
    struct DirectoryEntry {
        bool has_id;
        dev_t dev;
        ino_t ino;
        std::string path;
    };
    static auto * const directories = new std::list<DirectoryEntry>;
    const PreserveErrno preserve;
    struct stat st {};
    const bool has_id = ::stat(value, &st) == 0;
    for (const auto & entry : *directories) {
        if ((has_id && entry.has_id && entry.dev == st.st_dev && entry.ino == st.st_ino) || entry.path == value) return entry.path.c_str();
    }
    directories->push_back({ has_id, has_id ? st.st_dev : dev_t{}, has_id ? st.st_ino : ino_t{}, value });
    return directories->back().path.c_str();
}

const char * recording_directory(bool lifecycle = false) noexcept {
    const auto mode = observation.load(std::memory_order_acquire);
    if (mode != Observation::Structure && !(lifecycle && mode == Observation::Off)) return nullptr;
    auto directory = runtime_directory.load(std::memory_order_acquire);
    if (directory != unpublished_directory) return directory;
    if (!lifecycle) return nullptr;

    // Early SQ allocations can precede the first explicit observer configuration.
    try {
        const PreserveErrno preserve;
        std::scoped_lock lock(directory_mutex);
        directory = runtime_directory.load(std::memory_order_acquire);
        if (directory != unpublished_directory) return directory;
        directory = read_runtime_directory();
        if (directory) {
            auto & state = lifecycle_state();
            state.sync_pid();
            state.replayed.insert(directory);
            runtime_directory.store(directory, std::memory_order_release);
        }
        return directory;
    }
    catch (...) {
        report_log_failure();
        return nullptr;
    }
}
thread_local std::int64_t service_scope = -1;

auto native_dlsym() {
    static const auto resolve = reinterpret_cast<decltype(&dlsym)>(dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.17"));
    return resolve;
}

void * resolve_symbol(void * handle, const char * name) {
    const PreserveErrno preserve;
    const auto resolve = native_dlsym();
    auto * symbol = resolve && handle ? resolve(handle, name) : nullptr;
    if (!symbol) std::fprintf(stderr, "prologue: cannot resolve native API %s: %s\n", name, dlerror());
    return symbol;
}

template <class Function> Function original(const char * name) { return reinterpret_cast<Function>(resolve_symbol(RTLD_NEXT, name)); }

// MemFabric loads the driver locally; RTLD_NEXT cannot reliably resolve that handle.
void * driver_symbol(const char * name) {
    const PreserveErrno preserve;
    static auto * handle = dlopen("libascend_hal.so", RTLD_NOW | RTLD_NODELETE);
    return resolve_symbol(handle, name);
}

struct HostTimestamp {
    std::uint64_t counter;
    std::int64_t raw_ns;
};

std::int64_t monotonic_raw_ns() {
    const PreserveErrno preserve;
    timespec now{};
    if (clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) return -1;
    return static_cast<std::int64_t>(now.tv_sec) * 1'000'000'000 + now.tv_nsec;
}

std::uint64_t host_counter() {
    std::uint64_t counter;

    asm volatile("isb; mrs %0, cntvct_el0" : "=r"(counter) : : "memory");
    return counter;
}

HostTimestamp host_timestamp() {
    // Match the profiler's AArch64 counter for ordering; RAW remains a separately observed measurement.
    return { host_counter(), monotonic_raw_ns() };
}

class RuntimeLog {
public:
    void append(const char * directory, const char * record, std::size_t size) noexcept {
        const auto process = getpid();
        if (process_ != process || directory_ != directory) {
            std::array<char, 4'096> path{};
            const auto length = std::snprintf(path.data(), path.size(), "%s/%d.jsonl", directory, process);
            if (length < 0 || static_cast<std::size_t>(length) >= path.size()) return report_log_failure();
            file_.reset(open(path.data(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600));
            process_ = process;
            directory_ = directory;
        }

        // Retry only interrupted writes that transferred zero bytes. Retrying an appended suffix would corrupt record framing.
        if (file_.get() < 0 || write_retry(file_.get(), record, size) != static_cast<ssize_t>(size)) report_log_failure();
    }

private:
    pid_t process_ = -1;
    UniqueFd file_;
    const char * directory_ = nullptr;
};

void append_bytes(const char * directory, const char * record, std::size_t size) noexcept {
    if (log_failed.load(std::memory_order_relaxed)) return;

    // POSIX teardown can log after C++ TLS destruction.
    static const auto key = []() -> std::optional<pthread_key_t> {
        pthread_key_t result;
        if (pthread_key_create(&result, [](void * log) { delete static_cast<RuntimeLog *>(log); }) != 0) return std::nullopt;
        return result;
    }();
    if (!key) return report_log_failure();
    auto * log = static_cast<RuntimeLog *>(pthread_getspecific(*key));
    if (!log) {
        auto owned = std::unique_ptr<RuntimeLog>(new (std::nothrow) RuntimeLog);
        if (!owned || pthread_setspecific(*key, owned.get()) != 0) return report_log_failure();
        log = owned.release();
    }
    log->append(directory, record, size);
}

void append_record(const char * directory, const char * record, int size, std::size_t capacity, bool lifecycle = false) noexcept {
    if (size < 0 || static_cast<std::size_t>(size) >= capacity) return report_log_failure();
    const auto length = static_cast<std::size_t>(size);
    append_bytes(directory, record, length);
    if (!lifecycle) return;

    try {
        const PreserveErrno preserve;
        std::scoped_lock lock(directory_mutex);
        auto & state = lifecycle_state();
        state.sync_pid();
        state.records.emplace_back(record, length);
        const auto current = runtime_directory.load(std::memory_order_acquire);
        if (current && current != unpublished_directory && current != directory) append_bytes(current, record, length);
    }
    catch (...) {
        report_log_failure();
    }
}

template <class... Values>
void record_call(const char * directory, const char * name, bool lifecycle, HostTimestamp begin, HostTimestamp end, const char * format,
                 Values... values) noexcept {
    const PreserveErrno preserve;
    if (begin.raw_ns < 0 || end.raw_ns < 0) return report_log_failure();
    std::array<char, 768> record{};
    const auto header = std::snprintf(record.data(),
                                      record.size(),
                                      "{\"api\":\"%s\",\"thread\":%ld,\"begin_counter\":%ju,\"end_counter\":%ju,"
                                      "\"begin_raw_ns\":%jd,\"end_raw_ns\":%jd,",
                                      name,
                                      syscall(SYS_gettid),
                                      static_cast<std::uintmax_t>(begin.counter),
                                      static_cast<std::uintmax_t>(end.counter),
                                      static_cast<std::intmax_t>(begin.raw_ns),
                                      static_cast<std::intmax_t>(end.raw_ns));
    if (header < 0 || static_cast<std::size_t>(header) >= record.size()) return report_log_failure();
    const auto body = std::snprintf(record.data() + header, record.size() - static_cast<std::size_t>(header), format, values...);
    append_record(directory, record.data(), body < 0 ? body : header + body, record.size(), lifecycle);
}

class CallRecord {
public:
    CallRecord(const char * name, bool lifecycle = false) : directory_(recording_directory(lifecycle)), name_(name), lifecycle_(lifecycle) {}
    explicit operator bool() const { return directory_ != nullptr; }
    void start() { begin_ = host_timestamp(); }

    template <class... Values> void write(HostTimestamp end, const char * format, Values... values) const noexcept {
        record_call(directory_, name_, lifecycle_, begin_, end, format, values...);
    }

private:
    const char * directory_;
    const char * name_;
    bool lifecycle_;
    HostTimestamp begin_{};
};

class DriverCall {
public:
    explicit DriverCall(const char * name, bool lifecycle = false) noexcept : sample_(name, !lifecycle), record_(name, lifecycle) {
        if (record_) record_.start();
    }

    drvError_t finish(drvError_t result, std::uint32_t device, std::uint32_t system, std::uint32_t queue, std::uint32_t stream = 0,
                      std::uint32_t tasks = 0) const noexcept {
        sample_.finish(static_cast<int>(result), tasks);
        if (!record_) return result;

        record_.write(host_timestamp(),
                      "\"device\":%u,\"task_system\":%u,\"queue\":%u,\"stream\":%u,\"tasks\":%u,\"service\":%lld,\"result\":%d}\n",
                      device,
                      system,
                      queue,
                      stream,
                      tasks,
                      static_cast<long long>(service_scope),
                      static_cast<int>(result));
        return result;
    }

    drvError_t finish(drvError_t result, const void * source, const void * destination, std::size_t bytes) const noexcept {
        sample_.finish(static_cast<int>(result), 0, bytes);
        if (!record_) return result;

        // Driver workers need no ACL context; observing a completed transfer must not create or query one.
        record_.write(host_timestamp(),
                      "\"source\":\"%llx\",\"destination\":\"%llx\",\"bytes\":%zu,\"result\":%d}\n",
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(source)),
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(destination)),
                      bytes,
                      static_cast<int>(result));
        return result;
    }

private:
    RuntimeSample sample_;
    CallRecord record_;
};

struct RuntimeOperands {
    std::optional<aclrtStream> stream{};
    aclrtEvent event = nullptr;
    std::size_t bytes = 0;
    int direction = -1;
    const void * source = nullptr;
    const void * destination = nullptr;
};

class RuntimeCall {
public:
    RuntimeCall(const char * name, RuntimeOperands operands, bool timing = true) noexcept : sample_(name, timing), record_(name), operands_(operands) {
        if (!record_) return;

        const PreserveErrno preserve;
        static const auto get_device = original<decltype(&aclrtGetDevice)>("aclrtGetDevice");
        static const auto get_stream = original<decltype(&aclrtStreamGetId)>("aclrtStreamGetId");
        if (get_device) device_status_ = get_device(&device_);
        if (operands.stream && get_stream) stream_status_ = get_stream(*operands.stream, &stream_);

        // Exclude observer-side identity lookup from the measured native call interval.
        record_.start();
    }

    aclError finish(aclError result) const noexcept {
        const PreserveErrno preserve;
        sample_.finish(static_cast<int>(result), 0, operands_.bytes, operands_.direction, operands_.source);
        if (!record_) return result;

        const auto end = host_timestamp();

        // Exact buffer ranges distinguish a completed driver transfer from staging or unrelated runtime copies.
        std::array<char, 128> buffers{};
        if (operands_.source != nullptr || operands_.destination != nullptr) {
            std::snprintf(buffers.data(),
                          buffers.size(),
                          ",\"source\":\"%llx\",\"destination\":\"%llx\"",
                          static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(operands_.source)),
                          static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(operands_.destination)));
        }

        record_.write(end,
                      "\"device\":%d,\"device_status\":%d,\"stream\":%d,\"stream_status\":%d,"
                      "\"bytes\":%zu,\"direction\":%d,\"event\":\"%llx\",\"result\":%d%s}\n",
                      device_,
                      device_status_,
                      stream_,
                      stream_status_,
                      operands_.bytes,
                      operands_.direction,
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(operands_.event)),
                      result,
                      buffers.data());

        return result;
    }

private:
    RuntimeSample sample_;
    CallRecord record_;
    RuntimeOperands operands_;
    std::int32_t device_ = -1;
    std::int32_t stream_ = -1;
    aclError device_status_ = -1;
    aclError stream_status_ = -1;
};

template <auto Hook, bool Timing = true, class... Args> aclError observe_runtime(const char * name, RuntimeOperands operands, Args... args) noexcept {
    static const auto call = original<decltype(Hook)>(name);
    if (!call) return ACL_ERROR_FAILURE;
    if constexpr (!Timing) {
        if (observation.load(std::memory_order_acquire) != Observation::Structure) return call(args...);
    }
    const RuntimeCall observed(name, operands, Timing);
    return observed.finish(call(args...));
}

template <auto Hook, class Finish, class... Args> drvError_t observe_driver(const char * name, bool lifecycle, Finish finish, Args... args) noexcept {
    static const auto call = reinterpret_cast<decltype(Hook)>(driver_symbol(name));
    if (!call) return DRV_ERROR_NOT_SUPPORT;
    const DriverCall observed(name, lifecycle);
    return finish(observed, call(args...));
}

template <auto Hook, class... Stream>
aclError observe_copy(const char * name, void * destination, std::size_t capacity, const void * source, std::size_t bytes, aclrtMemcpyKind direction,
                      Stream... stream) noexcept {
    const RuntimeOperands operands{ .stream = std::optional<aclrtStream>{ stream... },
                                    .bytes = bytes,
                                    .direction = static_cast<int>(direction),
                                    .source = source,
                                    .destination = destination };
    return observe_runtime<Hook>(name, operands, destination, capacity, source, bytes, direction, stream...);
}

// Only the counter read constrains the offset to the host clock.
template <class Counter> int bracket_counter(std::uint64_t * values, int attempts, Counter read_counter) noexcept {
    auto narrowest = std::numeric_limits<std::int64_t>::max();
    for (int attempt = 0; attempt < attempts; ++attempt) {
        const auto begin = monotonic_raw_ns();
        const auto [counter, status] = read_counter();
        const auto end = monotonic_raw_ns();
        if (begin < 0 || end < 0) return -1;
        if (status != 0) return status;
        if (end - begin >= narrowest) continue;

        narrowest = end - begin;
        values[0] = counter;
        values[1] = static_cast<std::uint64_t>(begin);
        values[2] = static_cast<std::uint64_t>(end);
    }
    return 0;
}

} // namespace

extern "C" int prologue_sample_host(std::uint64_t * values) noexcept {
    if (!values) return -1;
    const auto sample = host_timestamp();
    if (sample.raw_ns < 0) return -1;
    values[0] = sample.counter;
    values[1] = static_cast<std::uint64_t>(sample.raw_ns);
    return 0;
}

extern "C" int prologue_sample_host_clock(std::uint64_t * values) noexcept {
    if (!values) return -1;
    return bracket_counter(values, 1, [] { return std::pair{ host_counter(), 0 }; });
}

extern "C" int prologue_sample_device(std::uint32_t device, std::uint64_t * values) noexcept {
    if (!values) return -1;
    static const auto query = reinterpret_cast<decltype(&halGetDeviceInfo)>(driver_symbol("halGetDeviceInfo"));
    if (!query) return -1;
    return bracket_counter(values, 5, [device] {
        std::int64_t counter{};
        const auto status = query(device, MODULE_TYPE_SYSTEM, INFO_TYPE_SYS_COUNT, &counter);
        return std::pair{ static_cast<std::uint64_t>(counter), static_cast<int>(status) };
    });
}

extern "C" int prologue_set_runtime_enabled(int enabled) noexcept try {
    const PreserveErrno preserve;
    std::scoped_lock lock(directory_mutex);
    const auto previous = runtime_directory.load(std::memory_order_acquire);
    const auto next = read_runtime_directory();
    if (next && next != previous) {
        auto & state = lifecycle_state();
        state.sync_pid();
        if (state.replayed.insert(next).second) {
            for (const auto & record : state.records) append_bytes(next, record.data(), record.size());
        }
    }
    runtime_directory.store(next, std::memory_order_release);
    observation.store(enabled ? Observation::Structure : Observation::Off, std::memory_order_release);
    return log_failed.load(std::memory_order_relaxed) ? -1 : 0;
}
catch (...) {
    observation.store(Observation::Off, std::memory_order_release);
    return -1;
}

extern "C" std::int64_t prologue_set_service_scope(std::int64_t scope) noexcept { return std::exchange(service_scope, scope); }

extern "C" void * interposed_dlsym(void * handle, const char * name) noexcept asm("dlsym");
void * interposed_dlsym(void * handle, const char * name) noexcept {
    if (!name) return nullptr;

    // Torch-NPU resolves some SDK APIs through explicit handles; those calls must reach the same observer.
    const auto resolve = native_dlsym();
    if (resolve == nullptr) { return nullptr; }
    auto * native = resolve(handle, name);
    const std::string_view symbol(name);
    const auto observed = symbol.starts_with("aclrt") || symbol.starts_with("halSq") || symbol == "drvMemcpy" || symbol == "halMemcpy";
    if (native == nullptr || handle == RTLD_NEXT || !observed) return native;

    const PreserveErrno preserve;
    auto * candidate = resolve(RTLD_DEFAULT, name);
    if (candidate == nullptr) {
        dlerror();
        return native;
    }
    Dl_info owner{};
    Dl_info target{};
    if (dladdr(reinterpret_cast<void *>(&prologue_set_runtime_enabled), &owner) != 0 && dladdr(candidate, &target) != 0 && owner.dli_fbase == target.dli_fbase)
        return candidate;
    return native;
}

extern "C" aclError aclrtMemcpy(void * destination, std::size_t capacity, const void * source, std::size_t bytes, aclrtMemcpyKind direction) {
    return observe_copy<&aclrtMemcpy>(__func__, destination, capacity, source, bytes, direction);
}

extern "C" aclError aclrtMemcpyAsync(void * destination, std::size_t capacity, const void * source, std::size_t bytes, aclrtMemcpyKind direction,
                                     aclrtStream stream) {
    return observe_copy<&aclrtMemcpyAsync>(__func__, destination, capacity, source, bytes, direction, stream);
}

extern "C" DVresult drvMemcpy(DVdeviceptr destination, std::size_t capacity, DVdeviceptr source, std::size_t bytes) {
    const auto finish = [=](const DriverCall & observation, drvError_t result) {
        return observation.finish(result, reinterpret_cast<const void *>(source), reinterpret_cast<const void *>(destination), bytes);
    };
    return observe_driver<&drvMemcpy>(__func__, false, finish, destination, capacity, source, bytes);
}

extern "C" drvError_t halMemcpy(void * destination, std::size_t capacity, void * source, std::size_t bytes, memcpy_info * info) {
    const auto finish = [=](const DriverCall & observation, drvError_t result) { return observation.finish(result, source, destination, bytes); };
    return observe_driver<&halMemcpy>(__func__, false, finish, destination, capacity, source, bytes, info);
}

extern "C" aclError aclrtSynchronizeStream(aclrtStream stream) { return observe_runtime<&aclrtSynchronizeStream>(__func__, { .stream = stream }, stream); }

extern "C" aclError aclrtSynchronizeStreamWithTimeout(aclrtStream stream, std::int32_t timeout) {
    return observe_runtime<&aclrtSynchronizeStreamWithTimeout>(__func__, { .stream = stream }, stream, timeout);
}

extern "C" aclError aclrtSynchronizeDeviceWithTimeout(std::int32_t timeout) {
    return observe_runtime<&aclrtSynchronizeDeviceWithTimeout>(__func__, {}, timeout);
}

extern "C" aclError aclrtDestroyEvent(aclrtEvent event) { return observe_runtime<&aclrtDestroyEvent, false>(__func__, { .event = event }, event); }

extern "C" aclError aclrtRecordEvent(aclrtEvent event, aclrtStream stream) {
    return observe_runtime<&aclrtRecordEvent, false>(__func__, { .stream = stream, .event = event }, event, stream);
}

extern "C" aclError aclrtStreamWaitEvent(aclrtStream stream, aclrtEvent event) {
    return observe_runtime<&aclrtStreamWaitEvent>(__func__, { .stream = stream, .event = event }, stream, event);
}

extern "C" aclError aclrtStreamWaitEventWithTimeout(aclrtStream stream, aclrtEvent event, std::int32_t timeout) {
    return observe_runtime<&aclrtStreamWaitEventWithTimeout>(__func__, { .stream = stream, .event = event }, stream, event, timeout);
}

extern "C" aclError aclrtSynchronizeEvent(aclrtEvent event) { return observe_runtime<&aclrtSynchronizeEvent>(__func__, { .event = event }, event); }

extern "C" aclError aclrtSynchronizeEventWithTimeout(aclrtEvent event, std::int32_t timeout) {
    return observe_runtime<&aclrtSynchronizeEventWithTimeout>(__func__, { .event = event }, event, timeout);
}

extern "C" drvError_t halSqCqAllocate(std::uint32_t device, halSqCqInputInfo * input, halSqCqOutputInfo * output) {
    const auto finish = [=](const DriverCall & observation, drvError_t result) {
        if (result != DRV_ERROR_NONE || !input || !output || input->type != DRV_NORMAL_TYPE) return result;

        // The normal TS mailbox begins with StreamAllocInfo.streamId, not the physical SQ number.
        return observation.finish(result, device, input->tsId, output->sqId, input->info[0]);
    };
    // Queue identity is established during warmup and retained outside the observation window.
    return observe_driver<&halSqCqAllocate>(__func__, true, finish, device, input, output);
}

extern "C" drvError_t halSqCqFree(std::uint32_t device, halSqCqFreeInfo * input) {
    const auto finish = [=](const DriverCall & observation, drvError_t result) {
        if (result != DRV_ERROR_NONE || !input || input->type != DRV_NORMAL_TYPE) return result;
        return observation.finish(result, device, input->tsId, input->sqId);
    };
    return observe_driver<&halSqCqFree>(__func__, true, finish, device, input);
}

extern "C" drvError_t halSqTaskSend(std::uint32_t device, halTaskSendInfo * input) {
    const auto tasks = input ? input->sqe_num : 0;
    const auto finish = [=](const DriverCall & observation, drvError_t result) {
        if (!input || input->type != DRV_NORMAL_TYPE) return result;
        return observation.finish(result, device, input->tsId, input->sqId, 0, tasks);
    };
    return observe_driver<&halSqTaskSend>(__func__, false, finish, device, input);
}
