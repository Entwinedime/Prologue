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

#include <driver/ascend_hal.h>
#include <unistd.h>

extern "C" int prologue_set_runtime_enabled(int enabled) noexcept;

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
