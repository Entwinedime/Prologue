#include <barrier>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <acl/acl_rt.h>
#include <driver/ascend_hal.h>
#include <unistd.h>

extern "C" int prologue_set_runtime_enabled(int enabled) noexcept;
extern "C" int prologue_runtime_timing_start() noexcept;
extern "C" int prologue_runtime_timing_stop(const char * path, const char * mark_path) noexcept;

namespace {

void require(bool value, const char * message) {
    if (!value) throw std::runtime_error(message);
}

std::vector<std::string> read_lines(const std::filesystem::path & path) {
    std::ifstream log(path);
    std::vector<std::string> rows;
    for (std::string row; std::getline(log, row);) rows.push_back(std::move(row));
    return rows;
}

struct TempDir {
    std::filesystem::path path;

    explicit TempDir(std::filesystem::path target) : path(std::move(target)) { std::filesystem::create_directories(path); }
    ~TempDir() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void allocate() {
    halSqCqInputInfo input{};
    input.type = DRV_NORMAL_TYPE;
    input.tsId = 2;
    input.info[0] = 23;
    halSqCqOutputInfo output{};
    require(halSqCqAllocate(1, &input, &output) == DRV_ERROR_NONE && output.sqId == 17, "fake SQ allocation failed");
}

void send() {
    halTaskSendInfo input{};
    input.type = DRV_NORMAL_TYPE;
    input.tsId = 2;
    input.sqId = 17;
    input.sqe_num = 5;
    require(halSqTaskSend(1, &input) == DRV_ERROR_NONE, "fake SQ submission failed");
}

void run() {
    constexpr auto variable = "PROLOGUE_NATIVE_RUNTIME_DIR";
    const TempDir temp(std::filesystem::temp_directory_path() / ("native-calls-" + std::to_string(getpid())));
    const auto & directory = temp.path;
    const auto second_cut = directory / "second-cut";
    const auto lightweight = directory / "lightweight";
    std::filesystem::create_directories(second_cut);
    std::filesystem::create_directories(lightweight);
    require(unsetenv(variable) == 0, "cannot clear directory");
    allocate();
    require(setenv(variable, directory.c_str(), 1) == 0, "cannot set cold-start directory");
    allocate();
    const auto published = directory / ".";
    require(setenv(variable, published.c_str(), 1) == 0, "cannot change the published directory spelling");

    constexpr auto threads = 8;
    std::barrier start(threads + 1), enabled(threads + 1);
    std::vector<std::jthread> workers;
    for (auto i = 0; i < threads; ++i) {
        workers.emplace_back([&] {
            start.arrive_and_wait();
            for (auto attempt = 0; attempt < 32; ++attempt) send();
            enabled.arrive_and_wait();
            send();
        });
    }
    start.arrive_and_wait();
    const auto status = prologue_set_runtime_enabled(1);
    enabled.arrive_and_wait();
    workers.clear();
    require(status == 0, "cannot enable structural recording");

    const auto log_name = std::to_string(getpid()) + ".jsonl";
    const auto first_rows = read_lines(directory / log_name);
    require(!first_rows.empty() && first_rows[0].find("\"api\":\"halSqCqAllocate\"") != std::string::npos
                && first_rows[0].find("\"device\":1,\"task_system\":2,\"queue\":17,\"stream\":23") != std::string::npos,
            "cold allocation must identify the physical queue before the first post");
    for (std::size_t index = 1; index < first_rows.size(); ++index) {
        require(first_rows[index].find("\"api\":\"halSqTaskSend\"") != std::string::npos
                    && first_rows[index].find("\"device\":1,\"task_system\":2,\"queue\":17,\"stream\":0,\"tasks\":5") != std::string::npos,
                "posted work must resolve to the recorded allocation");
    }
    require(first_rows.size() >= static_cast<std::size_t>(threads) + 1, "every worker must observe the structural directory after publication");

    require(setenv(variable, second_cut.c_str(), 1) == 0 && prologue_set_runtime_enabled(1) == 0, "cannot switch to second cut directory");
    require(setenv(variable, (second_cut / ".").c_str(), 1) == 0 && prologue_set_runtime_enabled(1) == 0, "cannot re-enable second cut alias");
    send();
    const auto second_rows = read_lines(second_cut / log_name);
    require(second_rows.size() == 2 && second_rows[0].find("\"api\":\"halSqCqAllocate\"") != std::string::npos
                && second_rows[0].find("\"device\":1,\"task_system\":2,\"queue\":17,\"stream\":23") != std::string::npos
                && second_rows[1].find("\"api\":\"halSqTaskSend\"") != std::string::npos,
            "second cut must replay the cached allocation once before subsequent work");
    require(read_lines(directory / log_name).size() == first_rows.size(), "second cut replay must not duplicate records in the original directory");

    require(unsetenv(variable) == 0 && prologue_set_runtime_enabled(0) == 0, "cannot switch to lightweight mode");
    require(setenv(variable, lightweight.c_str(), 1) == 0, "cannot set a later directory");
    allocate();
    send();
    require(std::filesystem::is_empty(lightweight), "explicit Off must suppress later lifecycle discovery");

    // Verify timing mode skips aclrtRecordEvent / aclrtDestroyEvent while still recording synchronizations and driver sends.
    const auto timing_rt = directory / "timing-rt.jsonl";
    const auto timing_qm = directory / "timing-qm.jsonl";
    require(prologue_runtime_timing_start() == 0, "cannot start timing window");
    require(aclrtRecordEvent(nullptr, nullptr) == ACL_SUCCESS, "aclrtRecordEvent failed in timing mode");
    require(aclrtDestroyEvent(nullptr) == ACL_SUCCESS, "aclrtDestroyEvent failed in timing mode");
    require(aclrtSynchronizeStream(nullptr) == ACL_SUCCESS, "aclrtSynchronizeStream failed in timing mode");
    send();
    require(prologue_runtime_timing_stop(timing_rt.c_str(), timing_qm.c_str()) == 0, "cannot stop timing window");
    const auto timing_rows = read_lines(timing_rt);
    require(timing_rows.size() == 2, "timing mode must record only synchronize and task send, skipping event lifecycle APIs");
    require(timing_rows[0].find("\"api\":\"aclrtSynchronizeStream\"") != std::string::npos, "missing aclrtSynchronizeStream timing row");
    require(timing_rows[1].find("\"api\":\"halSqTaskSend\"") != std::string::npos, "missing halSqTaskSend timing row");
    for (const auto & row : timing_rows) {
        require(row.find("aclrtRecordEvent") == std::string::npos && row.find("aclrtDestroyEvent") == std::string::npos,
                "event record/destroy must be omitted in timing mode");
        const auto before_pos = row.find("\"before_raw_ns\":");
        const auto begin_pos = row.find(",\"begin_raw_ns\":");
        const auto end_pos = row.find(",\"end_raw_ns\":");
        require(before_pos != std::string::npos && begin_pos != std::string::npos && end_pos != std::string::npos, "timing row missing timestamps");
        const auto before_val = row.substr(before_pos + 16, begin_pos - (before_pos + 16));
        const auto begin_val = row.substr(begin_pos + 16, end_pos - (begin_pos + 16));
        require(before_val == begin_val, "non-structural timing calls must merge before_raw_ns and begin_raw_ns");
    }

    // Verify structural mode still records aclrtRecordEvent and aclrtDestroyEvent.
    const auto struct_events = directory / "struct-events";
    std::filesystem::create_directories(struct_events);
    require(setenv(variable, struct_events.c_str(), 1) == 0 && prologue_set_runtime_enabled(1) == 0, "cannot enable structural mode for event APIs");
    require(aclrtRecordEvent(nullptr, nullptr) == ACL_SUCCESS, "aclrtRecordEvent failed in structural mode");
    require(aclrtDestroyEvent(nullptr) == ACL_SUCCESS, "aclrtDestroyEvent failed in structural mode");
    require(prologue_set_runtime_enabled(0) == 0, "cannot disable structural mode");
    const auto struct_rows = read_lines(struct_events / log_name);
    bool saw_record = false;
    bool saw_destroy = false;
    for (const auto & row : struct_rows) {
        saw_record |= row.find("\"api\":\"aclrtRecordEvent\"") != std::string::npos;
        saw_destroy |= row.find("\"api\":\"aclrtDestroyEvent\"") != std::string::npos;
    }
    require(saw_record && saw_destroy, "structural mode must still record aclrtRecordEvent and aclrtDestroyEvent");
}

} // namespace

int main() {
    try {
        run();
        return 0;
    }
    catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
