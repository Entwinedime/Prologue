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

#include <nlohmann/json.hpp>

#include "core/contracts/serving.hpp"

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
    bool is_string() const;
    bool is_boolean() const;
    bool is_array() const;
    std::map<std::string_view, JsonValue> object() const;
    std::string wire_json() const;
    void append_comparison_key(std::string & output) const;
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
    enum class Input { Wire };
    JsonFile(std::string_view wire, Input);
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

std::int64_t read_integer(const nlohmann::json & value, std::string_view name);
std::int64_t read_nonnegative_integer(const nlohmann::json & value, std::string_view name);
std::vector<Request> read_requests(const nlohmann::json & source);
Parameters read_parameters(const nlohmann::json & source);
Expression read_expression(const nlohmann::json & value);
nlohmann::json expression_json(const Expression & expression);
nlohmann::json expression_json(const Expression & expression, const std::map<std::string, Expression> & arguments);
CanonicalJson canonical_json(const nlohmann::json & source);
CanonicalJson canonical_object(const std::map<std::string_view, JsonValue> & fields, std::string_view replaced = {}, const CanonicalJson & replacement = {});

// Measured conditions and optional traces share values only at explicit work-context boundaries.
class ContextValues {
public:
    template <class Index> static void encode(nlohmann::json & frame, const Index & index) {
        if (!frame.is_object()) return;
        for (auto & [name, value] : frame.items()) {
            if (snapshot(name) && value.is_object()) {
                for (auto & field : value) field = index(field);
            }
            else if (name == "callers" && value.is_array()) {
                for (auto & caller : value) encode(caller, index);
            }
            else if (nested(name)) { encode(value, index); }
        }
    }

    template <class Lookup> static void decode(nlohmann::json & frame, const Lookup & lookup) {
        if (!frame.is_object()) return;
        for (auto & [name, value] : frame.items()) {
            if (snapshot(name) && value.is_object()) {
                for (auto & field : value) field = lookup(field);
            }
            else if (name == "callers" && value.is_array()) {
                for (auto & caller : value) decode(caller, lookup);
            }
            else if (nested(name)) decode(value, lookup);
        }
    }

private:
    static bool snapshot(std::string_view name) {
        return name == "context" || name == "entry_context" || name == "exit_context" || name == "observation_context";
    }

    static bool nested(std::string_view name) { return name == "work" || name == "continuation"; }
};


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
