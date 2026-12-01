#pragma once

#include <concepts>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

inline constexpr std::size_t max_json_bytes = 64 * 1024 * 1024;
inline constexpr std::size_t max_json_depth = 128;
inline constexpr std::size_t max_json_nodes = 1'000'000;

template<class Object>
void require_fields(const Object & fields, std::initializer_list<std::string_view> allowed, std::string_view pointer) {
    for (const auto & [name, _] : fields) {
        bool known = false;
        for (const auto field : allowed) known |= name == field;
        if (!known) throw DiagnosticError({ErrorCode::invalid_value, std::string(pointer) + "/" + name, "unknown field"});
    }
}

struct StructuredValue {
    using Array = std::vector<StructuredValue>;
    using SortedObject = std::map<std::string, StructuredValue, std::less<>>;
    using Value = std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, Array, SortedObject>;

    Value value = nullptr;

    StructuredValue() = default;
    StructuredValue(std::nullptr_t) {}
    StructuredValue(bool input) : value(input) {}
    template<std::integral Integer> requires (!std::same_as<Integer, bool>)
    StructuredValue(Integer input) : value(integer(input)) {}
    StructuredValue(double input) : value(input) {}
    StructuredValue(std::string input) : value(std::move(input)) {}
    StructuredValue(std::string_view input) : value(std::string(input)) {}
    StructuredValue(const char * input) : StructuredValue(std::string_view(input)) {}
    StructuredValue(Array input) : value(std::move(input)) {}
    StructuredValue(SortedObject input) : value(std::move(input)) {}
    StructuredValue(std::initializer_list<SortedObject::value_type> fields);

    template<class T> requires requires(const T & input) {
        { convert_structured_value(input) } -> std::same_as<StructuredValue>;
    }
    StructuredValue(const T & input) : StructuredValue(convert_structured_value(input)) {}

    template<class T>
    StructuredValue(const std::vector<T> & input) : value(Array{}) {
        auto & output = elements();
        output.reserve(input.size());
        for (const auto & entry : input) output.emplace_back(entry);
    }

    template<class T>
    StructuredValue(const std::set<T> & input) : value(Array{}) {
        elements().reserve(input.size());
        for (const auto & entry : input) elements().emplace_back(entry);
    }

    template<class First, class Second>
    StructuredValue(const std::pair<First, Second> & input) : value(Array{input.first, input.second}) {}

    template<class T>
    StructuredValue(const std::map<std::string, T> & input) : value(SortedObject{}) {
        for (const auto & [key, entry] : input) members().emplace(key, entry);
    }

    static StructuredValue object() { return SortedObject{}; }
    static StructuredValue array(std::initializer_list<StructuredValue> items = {}) { return Array(items); }

    bool is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(value); }
    bool is_object() const noexcept { return std::holds_alternative<SortedObject>(value); }
    bool is_array() const noexcept { return std::holds_alternative<Array>(value); }
    bool contains(std::string_view key) const { return find(key) != nullptr; }

    Array & elements() { return std::get<Array>(value); }
    const Array & elements() const { return std::get<Array>(value); }
    SortedObject & members() { return std::get<SortedObject>(value); }
    const SortedObject & members() const { return std::get<SortedObject>(value); }

    const StructuredValue * find(std::string_view key) const;
    StructuredValue & operator[](std::string_view key) { return members()[std::string(key)]; }
    StructuredValue & operator[](std::size_t index) { return elements().at(index); }
    const StructuredValue & operator[](std::size_t index) const { return elements().at(index); }
    StructuredValue & at(std::string_view key) { return const_cast<StructuredValue &>(std::as_const(*this).at(key)); }
    const StructuredValue & at(std::string_view key) const;
    StructuredValue & at(std::size_t index) { return elements().at(index); }
    const StructuredValue & at(std::size_t index) const { return elements().at(index); }

    template<class T>
    T get() const {
        if constexpr (std::same_as<T, StructuredValue>) return *this;
        else if constexpr (std::same_as<T, bool> || std::same_as<T, std::string>) {
            return std::get<T>(value);
        } else if constexpr (std::same_as<T, double>) {
            if (const auto * real = std::get_if<double>(&value)) return *real;
            const auto stored = std::get<std::int64_t>(value);
            const auto converted = static_cast<double>(stored);
            if (converted >= 0x1p63 || static_cast<std::int64_t>(converted) != stored)
                throw std::out_of_range("JSON integer not exactly representable as binary64");
            return converted;
        } else if constexpr (std::integral<T>) {
            const auto stored = std::get<std::int64_t>(value);
            if (!std::in_range<T>(stored)) throw std::out_of_range("JSON integer out of range");
            return static_cast<T>(stored);
        } else if constexpr (requires { typename T::mapped_type; }) {
            T result;
            for (const auto & [key, entry] : members()) result.emplace(key, entry.get<typename T::mapped_type>());
            return result;
        } else if constexpr (requires { typename T::key_type; }) {
            T result;
            for (const auto & entry : elements()) result.emplace(entry.get<typename T::value_type>());
            return result;
        } else {
            T result;
            result.reserve(elements().size());
            for (const auto & entry : elements()) result.push_back(entry.get<typename T::value_type>());
            return result;
        }
    }

    template<class T>
    T get_or(std::string_view key, T fallback) const {
        if (const auto * entry = find(key)) return entry->get<T>();
        return fallback;
    }

    void push_back(StructuredValue item);
    std::size_t size() const { return is_array() ? elements().size() : is_object() ? members().size() : !is_null(); }
    bool empty() const { return size() == 0; }
    bool operator<(const StructuredValue & other) const;
    bool operator==(const StructuredValue &) const = default;

    Array::iterator begin() { return elements().begin(); }
    Array::iterator end() { return elements().end(); }
    Array::const_iterator begin() const { return elements().begin(); }
    Array::const_iterator end() const { return elements().end(); }

private:
    template<std::integral Integer>
    static std::int64_t integer(Integer input) {
        if (!std::in_range<std::int64_t>(input)) throw std::out_of_range("JSON integer out of int64 range");
        return static_cast<std::int64_t>(input);
    }
};

inline std::int64_t read_integer(const StructuredValue & value, std::string_view name) {
    if (const auto * number = std::get_if<std::int64_t>(&value.value)) return *number;
    throw std::invalid_argument("expected int64: " + std::string(name));
}

inline std::int64_t read_nonnegative_integer(const StructuredValue & value, std::string_view name) {
    const auto number = read_integer(value, name);
    if (number < 0) throw std::invalid_argument("expected nonnegative int64: " + std::string(name));
    return number;
}

class JsonDocument {
public:
    static Result<JsonDocument> parse(std::string_view input);
    static Result<JsonDocument> read(const std::filesystem::path & path);
    JsonDocument(JsonDocument &&) = default;
    JsonDocument & operator=(JsonDocument &&) = default;

    friend const StructuredValue & root_view(const JsonDocument & document) noexcept;

private:
    explicit JsonDocument(StructuredValue && root) : root_(std::make_unique<StructuredValue>(std::move(root))) {}
    std::unique_ptr<StructuredValue> root_;
};

const StructuredValue & root_view(const JsonDocument & document) noexcept;
const StructuredValue & root_view(JsonDocument &&) = delete;
const StructuredValue & root_view(const JsonDocument &&) = delete;

enum class DigestDomain { template_definition, template_frame, interface, layout, action, primitive, work,
                          manifest, release, build_step, shared };

Result<std::string> wire_json(const StructuredValue & value);
Result<std::string> canonical_utf8(const StructuredValue & value);
Result<std::string> content_id(DigestDomain domain, const StructuredValue & value);
Result<void> validate_release(const StructuredValue & release, std::span<const std::string> capture_ids);

} // namespace prologue
