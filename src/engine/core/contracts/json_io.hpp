#pragma once

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

namespace prologue {

nlohmann::json read_json(const std::filesystem::path & path);
std::string sha256(std::string_view bytes);

class Publication {
public:
    explicit Publication(std::filesystem::path destination);
    ~Publication();

    void append(const nlohmann::json & record);
    void write(const nlohmann::json & last);

private:
    std::filesystem::path destination_;
    std::filesystem::path temporary_;
    std::ofstream stream_;
};

} // namespace prologue
