#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

namespace prologue {

class JsonValue {
public:
    class Array;

    JsonValue(const nlohmann::json & value) : tree_(&value) {}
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
    friend class JsonFile;
    explicit JsonValue(void * wire) : wire_(wire) {}

    void * wire_ = nullptr;
    const nlohmann::json * tree_ = nullptr;
};

class JsonValue::Array {
public:
    class Cursor {
    public:
        JsonValue operator*() const { return tree_ ? JsonValue(*tree_) : JsonValue(wire_); }
        void operator++();
        bool operator==(std::default_sentinel_t) const { return remaining_ == 0; }

    private:
        friend class JsonValue;
        friend class Array;
        Cursor(void * wire, const nlohmann::json * tree, std::size_t count)
            : wire_(wire), tree_(tree), remaining_(count) {}

        void * wire_;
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
    JsonValue root() const;

private:
    struct Release {
        void operator()(void * document) const;
    };
    std::unique_ptr<void, Release> document_;
};

nlohmann::json read_json(const std::filesystem::path & path);
nlohmann::json parse_json(std::string_view frame);
std::string sha256(std::string_view bytes);

class Publication {
public:
    explicit Publication(std::filesystem::path destination);
    ~Publication();

    void append(const nlohmann::json & record);
    void write(const nlohmann::json & last);
    void encode(const std::function<void(std::ostream &)> & output);

private:
    void publish();

    std::filesystem::path destination_;
    std::filesystem::path temporary_;
    std::ofstream stream_;
};

} // namespace prologue
