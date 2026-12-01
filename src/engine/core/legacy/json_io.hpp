#pragma once

#include "core/legacy/result_bridge.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "core/contracts/json.hpp"
#include "core/contracts/expression.hpp"
#include "core/contracts/serving.hpp"
#include "core/contracts/sha256.hpp"

namespace prologue {

class JsonValue {
public:
    class Array;

    JsonValue(const nlohmann::json & value) : tree_(&value) {}
    JsonValue(const nlohmann::json &&) = delete;
    JsonValue at(std::string_view key) const;
    JsonValue at(std::size_t index) const;
    bool contains(std::string_view key) const;
    bool is_null() const;
    bool is_object() const;
    std::string_view text() const;
    std::int64_t integer() const;
    bool boolean() const;
    Array array() const;
    nlohmann::json materialize(std::initializer_list<std::string_view> omit = {}) const;

private:
    const nlohmann::json * tree_ = nullptr;
};

class JsonValue::Array {
public:
    class Cursor {
    public:
        JsonValue operator*() const { return JsonValue(*tree_); }
        void operator++();
        bool operator==(std::default_sentinel_t) const { return remaining_ == 0; }

    private:
        friend class JsonValue;
        friend class Array;
        Cursor(const nlohmann::json * tree, std::size_t count)
            : tree_(tree), remaining_(count) {}
        const nlohmann::json * tree_;
        std::size_t remaining_;
    };

    Cursor begin() const { return first_; }
    std::default_sentinel_t end() const { return {}; }
    std::size_t size() const { return first_.remaining_; }

private:
    friend class JsonValue;
    explicit Array(Cursor first) : first_(first) {}
    Cursor first_;
};

class JsonFile {
public:
    explicit JsonFile(const std::filesystem::path & path);
    friend JsonValue root_view(const JsonFile & file) noexcept { return file.value_; }

private:
    nlohmann::json value_;
};

nlohmann::json read_json(const std::filesystem::path & path);
nlohmann::json parse_json(std::string_view frame);
JsonValue root_view(JsonFile &&) = delete;
JsonValue root_view(const JsonFile &&) = delete;
StructuredValue structured_json(const nlohmann::json & value);
nlohmann::json legacy_json(const StructuredValue & input);
inline void to_json(nlohmann::json & destination, const StructuredValue & input) { destination = legacy_json(input); }
std::int64_t read_integer(const nlohmann::json & value, std::string_view name);
std::int64_t read_nonnegative_integer(const nlohmann::json & value, std::string_view name);
std::vector<Request> read_requests(const nlohmann::json & value);
Parameters read_parameters(const nlohmann::json & value);
std::span<const nlohmann::json> admitted_members(const nlohmann::json & work);

inline Expression read_expression(const nlohmann::json & value) {
    return unwrap_or_throw(Expression::parse(structured_json(value)));
}
std::string content_id(DigestDomain domain, const nlohmann::json & value);
nlohmann::json diagnostic_json(const Diagnostic & diagnostic);

class Publication {
public:
    explicit Publication(std::filesystem::path destination);
    ~Publication();

    void append(const nlohmann::json & record);
    void write(const nlohmann::json & last);
    void encode(const std::function<void(std::ostream &)> & output);

private:
    void append_bytes(std::string_view bytes);
    void publish();

    std::filesystem::path destination_;
    std::filesystem::path temporary_;
    std::ofstream stream_;
    Sha256 written_;
};

} // namespace prologue

NLOHMANN_JSON_NAMESPACE_BEGIN
inline prologue::StructuredValue convert_structured_value(const json & input) { return prologue::structured_json(input); }
NLOHMANN_JSON_NAMESPACE_END
