#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace prologue::ascend {

enum class Observation : std::uint8_t { Off, Structure, Timing };
extern std::atomic<Observation> observation;
extern std::atomic_bool host_activity;

class RuntimeSample {
public:
    explicit RuntimeSample(const char * name, bool enabled = true) noexcept;
    void enter() noexcept;
    void finish(int result, std::uint32_t tasks = 0, std::size_t bytes = 0, int direction = -1,
                const void * source = nullptr) const noexcept;

private:
    const char * name_;
    std::uint64_t epoch_;
    std::int64_t before_;
    std::int64_t begin_ = 0;
};

extern "C" bool prologue_ascend_host_timing_active() noexcept;
extern "C" void prologue_ascend_queue_mark_recorded(std::int64_t counter) noexcept;
extern "C" int prologue_runtime_timing_start() noexcept;
extern "C" int prologue_runtime_timing_stop(const char * path, const char * mark_path) noexcept;

#ifdef PROLOGUE_TIMING_TEST
enum class TimingHook : std::uint8_t { BeforeAdmission, Admitted, BeforeRetirement };
extern void (*timing_hook)(TimingHook);
#endif

} // namespace prologue::ascend
