#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <exception>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <linux/perf_event.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "fd.hpp"

namespace {

using prologue::ascend::UniqueFd;
using prologue::ascend::write_all;

[[noreturn]] void fail(const char * operation) { throw std::system_error(errno, std::generic_category(), operation); }

std::uint64_t raw_ns() {
    timespec time{};
    if (clock_gettime(CLOCK_MONOTONIC_RAW, &time) != 0) fail("read scheduler observation clock");
    return static_cast<std::uint64_t>(time.tv_sec) * 1'000'000'000 + static_cast<std::uint64_t>(time.tv_nsec);
}

struct TimedRecord {
    perf_event_header header;
    std::uint64_t time;
};

class ThreadActivity {
public:
    ThreadActivity(pid_t thread, std::size_t page) : thread_(thread), mapping_size_(page * 257) {
        perf_event_attr options{};
        options.size = sizeof(options);
        options.type = PERF_TYPE_SOFTWARE;
        options.config = PERF_COUNT_SW_DUMMY;
        options.sample_type = PERF_SAMPLE_TIME;
        options.disabled = options.use_clockid = options.sample_id_all = options.context_switch = 1;
        options.clockid = CLOCK_MONOTONIC_RAW;
        options.watermark = 1;
        options.wakeup_watermark = static_cast<std::uint32_t>(page * 128);
        fd_.reset(static_cast<int>(syscall(SYS_perf_event_open, &options, thread, -1, -1, PERF_FLAG_FD_CLOEXEC)));
        if (fd_.get() < 0) fail("open native scheduler observation");

        const auto mapping = mmap(nullptr, mapping_size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_.get(), 0);
        if (mapping == MAP_FAILED) fail("map native scheduler buffer");
        ring_ = static_cast<perf_event_mmap_page *>(mapping);
        switches_.reserve(4'096);
    }

    ~ThreadActivity() { munmap(ring_, mapping_size_); }

    int descriptor() const { return fd_.get(); }

    void start() {
        control(PERF_EVENT_IOC_ENABLE, "start native scheduler observation");
        begin_ = raw_ns();
    }

    void disable() { control(PERF_EVENT_IOC_DISABLE, "stop native scheduler observation"); }

    void drain() {
        auto head_ref = std::atomic_ref(ring_->data_head);
        static_assert(decltype(head_ref)::is_always_lock_free);
        const auto head = head_ref.load(std::memory_order_acquire);
        auto position = ring_->data_tail;
        while (position < head) {
            const auto header = read<perf_event_header>(position);
            if (header.size < sizeof(header) || header.size > head - position || (header.type == PERF_RECORD_SWITCH && header.size != sizeof(TimedRecord)))
                throw std::runtime_error("native scheduler buffer has an incomplete record");
            lost_ |= header.type == PERF_RECORD_LOST || header.type == PERF_RECORD_LOST_SAMPLES;
            if (header.type == PERF_RECORD_SWITCH) switches_.push_back(read<TimedRecord>(position));
            position += header.size;
        }
        std::atomic_ref(ring_->data_tail).store(head, std::memory_order_release);
    }

    std::string line(std::uint64_t end) {
        drain();
        auto output = "{\"thread\":" + std::to_string(thread_) + ",\"window_ns\":[" + std::to_string(begin_) + ',' + std::to_string(end)
                      + "],\"lost\":" + (lost_ ? "true" : "false") + ",\"switches\":[";
        for (const auto & event : switches_) {
            if (output.back() != '[') output += ',';
            output += '[' + std::to_string(event.time);
            output += (event.header.misc & PERF_RECORD_MISC_SWITCH_OUT) ? ",false]" : ",true]";
        }
        return output + "]}\n";
    }

private:
    void control(unsigned long request, const char * operation) {
        if (ioctl(fd_.get(), request, 0) != 0) fail(operation);
    }

    template <class Record> Record read(std::uint64_t position) const {
        Record record{};
        const auto * data = reinterpret_cast<const char *>(ring_) + ring_->data_offset;
        const auto offset = position % ring_->data_size;
        const auto first = std::min<std::uint64_t>(sizeof(record), ring_->data_size - offset);
        std::memcpy(&record, data + offset, first);
        std::memcpy(reinterpret_cast<char *>(&record) + first, data, sizeof(record) - first);
        return record;
    }

    pid_t thread_;
    UniqueFd fd_;
    std::size_t mapping_size_;
    perf_event_mmap_page * ring_;
    std::uint64_t begin_{};
    bool lost_ = false;
    std::vector<TimedRecord> switches_;
};

class Activity {
public:
    explicit Activity(std::span<const pid_t> threads) {
        const auto page = sysconf(_SC_PAGESIZE);
        if (page < 0) fail("read native scheduler page size");
        for (const auto thread : threads) {
            try {
                threads_.emplace_back(thread, static_cast<std::size_t>(page));
            }
            catch (const std::system_error & error) {
                if (error.code().value() != ESRCH) throw;
            }
        }
        reader_ = std::jthread([this](std::stop_token stop) { read(stop); });
        for (auto & thread : threads_) thread.start();
    }

    void stop(const char * path) {
        const auto end = raw_ns();

        // Keep draining ready rings until every producer is disabled.
        for (auto & thread : threads_) thread.disable();
        reader_.request_stop();
        reader_.join();
        if (failure_) std::rethrow_exception(failure_);

        const UniqueFd output(open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        if (output.get() < 0) fail("open CPU activity evidence");
        for (auto & thread : threads_)
            if (!write_all(output.get(), thread.line(end))) fail("write CPU activity evidence");
    }

private:
    void read(std::stop_token stop) try {
        std::vector<pollfd> descriptors;
        for (const auto & thread : threads_) descriptors.push_back({ thread.descriptor(), POLLIN, 0 });
        while (!stop.stop_requested()) {
            const auto result = poll(descriptors.data(), descriptors.size(), 100);
            if (result < 0 && errno != EINTR) fail("poll worker activity");
            if (result <= 0) continue;
            for (std::size_t index = 0; index < descriptors.size(); ++index) {
                if (descriptors[index].revents & POLLIN) threads_[index].drain();
                if (descriptors[index].revents & POLLHUP) descriptors[index].fd = -1;
            }
        }
    }
    catch (...) {
        failure_ = std::current_exception();
    }

    std::deque<ThreadActivity> threads_;
    std::exception_ptr failure_;
    std::jthread reader_;
};

template <class Result, class Operation> Result activity_call(Result failure, Operation operation) noexcept {
    try {
        return operation();
    }
    catch (const std::exception & error) {
        std::fprintf(stderr, "prologue: %s\n", error.what());
    }
    catch (...) {
    }
    return failure;
}

} // namespace

extern "C" void * prologue_thread_activity_start(const pid_t * threads, std::size_t count) noexcept {
    if (count && !threads) return nullptr;
    return activity_call(static_cast<Activity *>(nullptr), [&] { return std::make_unique<Activity>(std::span(threads, count)).release(); });
}

extern "C" int prologue_thread_activity_stop(void * handle, const char * path) noexcept {
    const std::unique_ptr<Activity> activity(static_cast<Activity *>(handle));
    if (!activity || !path) return -1;
    return activity_call(-1, [&] {
        activity->stop(path);
        return 0;
    });
}
