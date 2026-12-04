#include "runtime_timing.hpp"

#include <algorithm>
#include <barrier>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <unistd.h>

namespace {
using namespace prologue::ascend;

std::barrier rendezvous{ 2 };
thread_local bool pause_here = false;
TimingHook pause_at = TimingHook::BeforeAdmission;

void hook(TimingHook point) {
    if (pause_here && point == pause_at) {
        rendezvous.arrive_and_wait();
        rendezvous.arrive_and_wait();
    }
}

void require(bool result) {
    if (!result) throw std::runtime_error("runtime timing session lost or inherited observations");
}

struct Output {
    std::string intervals;
    std::string marks;
};

class Capture {
public:
    Capture() : directory_(std::filesystem::temp_directory_path() / ("prologue-timing-test-" + std::to_string(getpid()))) {
        std::filesystem::create_directory(directory_);
    }

    ~Capture() {
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }

    static void start() { require(prologue_runtime_timing_start() == 0); }

    Output stop() const {
        const auto intervals = directory_ / "intervals";
        const auto marks = directory_ / "marks";
        require(prologue_runtime_timing_stop(intervals.c_str(), marks.c_str()) == 0);
        return { read(intervals), read(marks) };
    }

private:
    static std::string read(const std::filesystem::path & path) {
        std::ifstream source(path, std::ios::binary);
        require(source.is_open());
        std::string result(std::filesystem::file_size(path), '\0');
        require(static_cast<bool>(source.read(result.data(), static_cast<std::streamsize>(result.size()))));
        return result;
    }
    std::filesystem::path directory_;
};

void record(const char * api, std::int64_t counter) {
    RuntimeSample sample(api);
    sample.finish(0);
    prologue_ascend_queue_mark_recorded(counter);
}

void admission(const Capture & capture) {
    pause_at = TimingHook::BeforeAdmission;
    capture.start();
    std::jthread writer([] {
        pause_here = true;
        prologue_ascend_queue_mark_recorded(1);
    });
    rendezvous.arrive_and_wait();
    require(capture.stop().marks.empty());
    capture.start();
    rendezvous.arrive_and_wait();
    writer.join();
    record("new_session", 2);
    const auto result = capture.stop();
    require(result.intervals.find("new_session") != std::string::npos && result.marks.find(",2,") != std::string::npos
            && result.marks.find(",1,") == std::string::npos);
}

void admitted(const Capture & capture) {
    pause_at = TimingHook::Admitted;
    capture.start();
    std::jthread writer([] {
        pause_here = true;
        prologue_ascend_queue_mark_recorded(42);
    });
    rendezvous.arrive_and_wait();
    Output result;
    std::jthread stopper([&] { result = capture.stop(); });
    while (prologue_ascend_host_timing_active()) std::this_thread::yield();
    rendezvous.arrive_and_wait();
    writer.join();
    stopper.join();
    require(result.marks.find(",42,") != std::string::npos);
}

void old_sample(const Capture & capture) {
    capture.start();
    std::jthread writer([] {
        RuntimeSample sample("old_session");
        rendezvous.arrive_and_wait();
        rendezvous.arrive_and_wait();
        sample.finish(0);
    });
    rendezvous.arrive_and_wait();
    require(capture.stop().intervals.empty());
    capture.start();
    rendezvous.arrive_and_wait();
    writer.join();
    require(capture.stop().intervals.empty());
}

void retirement(const Capture & capture) {
    pause_at = TimingHook::BeforeRetirement;
    for (const bool retired_first : { true, false }) {
        capture.start();
        std::jthread writer([] {
            record("retiring", 3);
            pause_here = true;
        });
        rendezvous.arrive_and_wait();
        if (retired_first) {
            rendezvous.arrive_and_wait();
            writer.join();
        }
        const auto result = capture.stop();
        if (!retired_first) {
            rendezvous.arrive_and_wait();
            writer.join();
        }
        require(result.intervals.find("retiring") != std::string::npos && std::ranges::count(result.marks, '\n') == 1);
    }
}

void stress(const Capture & capture) {
    std::barrier windows{ 9 };
    std::vector<std::jthread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&, i] {
            for (int epoch = 1; epoch <= 12; ++epoch) {
                windows.arrive_and_wait();
                for (int calls = 0; calls < 250; ++calls) record("stress", epoch);
                if (i < 4 && epoch == 6) {
                    windows.arrive_and_drop();
                    return;
                }
                windows.arrive_and_wait();
            }
        });
    }
    for (int epoch = 1; epoch <= 12; ++epoch) {
        capture.start();
        windows.arrive_and_wait();
        windows.arrive_and_wait();
        const auto result = capture.stop();
        const auto expected = epoch <= 6 ? 2'000 : 1'000;
        require(std::ranges::count(result.intervals, '\n') == expected && std::ranges::count(result.marks, '\n') == expected);
    }
}

} // namespace

int main() {
    try {
        const Capture capture;
        timing_hook = hook;
        admission(capture);
        admitted(capture);
        old_sample(capture);
        retirement(capture);
        stress(capture);
        capture.start();
        require(prologue_runtime_timing_stop(nullptr, nullptr) == -1);
        capture.start();
        require(capture.stop().marks.empty());
        capture.start();
        {
            RuntimeSample merged("merged_enter");
            merged.finish(0);
        }
        const auto merged = capture.stop();
        const auto before_pos = merged.intervals.find("\"before_raw_ns\":");
        const auto begin_pos = merged.intervals.find(",\"begin_raw_ns\":");
        const auto end_pos = merged.intervals.find(",\"end_raw_ns\":");
        require(before_pos != std::string::npos && begin_pos != std::string::npos && end_pos != std::string::npos);
        require(merged.intervals.substr(before_pos + 16, begin_pos - (before_pos + 16)) == merged.intervals.substr(begin_pos + 16, end_pos - (begin_pos + 16)));
        return 0;
    }
    catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
