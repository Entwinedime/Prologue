#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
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

inline std::string append_json_pointer(std::string_view base, std::string_view token) {
    std::string pointer(base);
    pointer += '/';
    for (char ch : token) {
        if (ch == '~') pointer += "~0";
        else if (ch == '/') pointer += "~1";
        else pointer += ch;
    }
    return pointer;
}

template<class Object>
[[nodiscard]] Result<void> require_fields(const Object & fields, std::initializer_list<std::string_view> allowed, std::string_view pointer) {
    for (const auto & [name, _] : fields) {
        bool known = false;
        for (const auto field : allowed) known |= name == field;
        if (!known) return invalid_value("unknown field", append_json_pointer(pointer, name));
    }
    return {};
}

struct StructuredValue {
    using Array = std::vector<StructuredValue>;
    using SortedObject = std::map<std::string, StructuredValue, std::less<>>;
    using Value = std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, Array, SortedObject>;

    Value value = nullptr;

    StructuredValue() = default;
    StructuredValue(std::nullptr_t) {}
    StructuredValue(bool input) : value(input) {}
    template<std::integral Integer>
        requires (!std::same_as<Integer, bool> && std::numeric_limits<Integer>::digits <= 63)
    StructuredValue(Integer input) : value(static_cast<std::int64_t>(input)) {}

    template<std::unsigned_integral Integer> requires (std::numeric_limits<Integer>::digits > 63)
    StructuredValue(Integer) = delete;

    template<std::unsigned_integral Integer> requires (!std::same_as<Integer, bool>)
    [[nodiscard]] static Result<StructuredValue> checked_integer(Integer input, std::string pointer = {}) {
        if (!std::in_range<std::int64_t>(input))
            return std::unexpected(Diagnostic{ErrorCode::overflow, std::move(pointer), "JSON integer exceeds int64"});
        return StructuredValue(static_cast<std::int64_t>(input));
    }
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

    template<class T> bool is_type() const noexcept { return std::holds_alternative<T>(value); }
    std::size_t get_ordinal() const { return static_cast<std::size_t>(get<std::int64_t>()); }
    std::string diagnostic_text() const;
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

    template<class T> requires (!std::integral<T> || std::same_as<T, bool> || std::same_as<T, std::int64_t>)
    T get() const {
        if constexpr (std::same_as<T, StructuredValue>) return *this;
        else if constexpr (std::same_as<T, bool> || std::same_as<T, std::string>) {
            return std::get<T>(value);
        } else if constexpr (std::same_as<T, double>) {
            return std::get<double>(value);
        } else if constexpr (std::integral<T>) {
            return std::get<std::int64_t>(value);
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

};

// For table ordinals already bounded by a validated wire integer or an allocated table.
constexpr std::int64_t wire_ordinal(std::size_t value) noexcept {
    return static_cast<std::int64_t>(value);
}

inline StructuredValue wire_ordinals(std::span<const std::size_t> values) {
    StructuredValue::Array items;
    items.reserve(values.size());
    for (const auto ordinal : values) items.emplace_back(wire_ordinal(ordinal));
    return items;
}


class JsonCursor {
public:
    explicit JsonCursor(const StructuredValue & value, std::string pointer = {})
        : value_(&value), pointer_(std::move(pointer)) {}
    JsonCursor(const StructuredValue &&, std::string = {}) = delete;

    [[nodiscard]] Result<JsonCursor> field(std::string_view key) const;
    [[nodiscard]] Result<std::optional<JsonCursor>> optional_field(std::string_view key) const;
    [[nodiscard]] Result<JsonCursor> element(std::size_t index) const;

    [[nodiscard]] Result<void> require_fields(std::initializer_list<std::string_view> allowed) const {
        return as<StructuredValue::SortedObject>().and_then([&](const auto * fields) {
            return prologue::require_fields(*fields, allowed, pointer_);
        });
    }

    template<class T>
    [[nodiscard]] Result<const T *> as() const {
        if (const auto * value = std::get_if<T>(&value_->value)) return value;
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, pointer_, "unexpected JSON type"});
    }

    template<class T>
    [[nodiscard]] Result<const T *> as(std::string_view key) const {
        return field(key).and_then([](const JsonCursor & node) { return node.as<T>(); });
    }

    template<class T>
    [[nodiscard]] Result<T> read() const {
        if constexpr (std::same_as<T, StructuredValue>) return *value_;
        else if constexpr (std::same_as<T, bool> || std::same_as<T, std::string>) {
            return as<T>().transform([](const T * field) { return *field; });
        } else if constexpr (std::same_as<T, double>) {
            if (const auto * real = std::get_if<double>(&value_->value)) return *real;
            auto number = as<std::int64_t>();
            if (!number) return std::unexpected(std::move(number.error()));
            const auto converted = static_cast<double>(**number);
            if (converted >= 0x1p63 || static_cast<std::int64_t>(converted) != **number)
                return invalid_value("JSON integer not exactly representable as binary64", pointer_);
            return converted;
        } else if constexpr (std::integral<T>) {
            auto number = as<std::int64_t>();
            if (!number) return std::unexpected(std::move(number.error()));
            if (!std::in_range<T>(**number)) return invalid_value("JSON integer out of range", pointer_);
            return static_cast<T>(**number);
        } else if constexpr (requires { typename T::mapped_type; }) {
            const auto fields = as<StructuredValue::SortedObject>();
            if (!fields) return std::unexpected(fields.error());
            T result;
            for (const auto & [key, value] : **fields) {
                auto field = JsonCursor(value, append_json_pointer(pointer_, key)).read<typename T::mapped_type>();
                if (!field) return std::unexpected(std::move(field.error()));
                result.emplace(key, *std::move(field));
            }
            return result;
        } else {
            const auto items = as<StructuredValue::Array>();
            if (!items) return std::unexpected(items.error());
            T result;
            if constexpr (requires { result.reserve((**items).size()); }) result.reserve((**items).size());
            for (std::size_t i = 0; i < (**items).size(); ++i) {
                auto item = JsonCursor((**items)[i], append_json_pointer(pointer_, std::to_string(i))).read<typename T::value_type>();
                if (!item) return std::unexpected(std::move(item.error()));
                if constexpr (requires { result.push_back(*std::move(item)); }) result.push_back(*std::move(item));
                else if (!result.emplace(*std::move(item)).second)
                    return std::unexpected(Diagnostic{ErrorCode::conflict, append_json_pointer(pointer_, std::to_string(i)), "duplicate set element"});
            }
            return result;
        }
    }

    template<class T>
    [[nodiscard]] Result<T> read(std::string_view key) const {
        auto node = field(key);
        if (!node) return std::unexpected(std::move(node.error()));
        return node->read<T>();
    }

    template<class T>
    [[nodiscard]] Result<T> read_or(std::string_view key, T fallback) const {
        return optional_field(key).and_then([&](const std::optional<JsonCursor> & node) -> Result<T> {
            if (node) return node->read<T>();
            return std::move(fallback);
        });
    }

    const StructuredValue & value() const noexcept { return *value_; }
    std::string pointer() const { return pointer_; }

private:
    const StructuredValue * value_;
    std::string pointer_;
};

extern template Result<bool> JsonCursor::read<bool>() const;
extern template Result<std::int64_t> JsonCursor::read<std::int64_t>() const;
extern template Result<std::size_t> JsonCursor::read<std::size_t>() const;
extern template Result<double> JsonCursor::read<double>() const;
extern template Result<std::string> JsonCursor::read<std::string>() const;
extern template Result<std::vector<std::string>> JsonCursor::read<std::vector<std::string>>() const;
extern template Result<std::vector<std::size_t>> JsonCursor::read<std::vector<std::size_t>>() const;
extern template Result<std::set<std::string>> JsonCursor::read<std::set<std::string>>() const;
extern template Result<std::set<std::size_t>> JsonCursor::read<std::set<std::size_t>>() const;
extern template Result<std::map<std::string, std::int64_t>> JsonCursor::read<std::map<std::string, std::int64_t>>() const;
extern template Result<bool> JsonCursor::read<bool>(std::string_view) const;
extern template Result<std::int64_t> JsonCursor::read<std::int64_t>(std::string_view) const;
extern template Result<std::size_t> JsonCursor::read<std::size_t>(std::string_view) const;
extern template Result<double> JsonCursor::read<double>(std::string_view) const;
extern template Result<std::string> JsonCursor::read<std::string>(std::string_view) const;
extern template Result<std::vector<std::string>> JsonCursor::read<std::vector<std::string>>(std::string_view) const;
extern template Result<std::vector<std::size_t>> JsonCursor::read<std::vector<std::size_t>>(std::string_view) const;
extern template Result<std::set<std::string>> JsonCursor::read<std::set<std::string>>(std::string_view) const;
extern template Result<std::set<std::size_t>> JsonCursor::read<std::set<std::size_t>>(std::string_view) const;
extern template Result<std::map<std::string, std::int64_t>> JsonCursor::read<std::map<std::string, std::int64_t>>(std::string_view) const;

[[nodiscard]] Result<std::string> read_json_bytes(const std::filesystem::path & path);

class JsonDocument {
public:
    [[nodiscard]] static Result<JsonDocument> parse(std::string_view input, std::int64_t * root_request_id = nullptr);
    [[nodiscard]] static Result<JsonDocument> read(const std::filesystem::path & path);
    JsonDocument(JsonDocument &&) = default;
    JsonDocument & operator=(JsonDocument &&) = default;

    friend const StructuredValue & root_view(const JsonDocument & document) noexcept;

private:
    explicit JsonDocument(StructuredValue && root) : root_(std::make_unique<StructuredValue>(std::move(root))) {}
    std::unique_ptr<StructuredValue> root_;
};

template<class Reader>
auto parse_field(const JsonCursor & owner, std::string_view name, Reader read) {
    return owner.field(name).and_then([&](const JsonCursor & field) { return read(field.value()); });
}

template<class T, class Reader>
[[nodiscard]] Result<void> read_rows(const JsonCursor & owner, std::string_view name, std::vector<T> & result, Reader read) {
    const auto rows = owner.as<StructuredValue::Array>(name);
    if (!rows) return std::unexpected(rows.error());
    result.reserve((**rows).size());
    for (const auto & row : **rows) {
        auto parsed = read(row);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.push_back(*std::move(parsed));
    }
    return {};
}

const StructuredValue & root_view(const JsonDocument & document) noexcept;
const StructuredValue & root_view(JsonDocument &&) = delete;
const StructuredValue & root_view(const JsonDocument &&) = delete;

enum class DigestDomain { template_definition, template_frame, interface, layout, action, primitive, work,
                          manifest, release, build_step, shared };

[[nodiscard]] Result<std::string> wire_json(const StructuredValue & value);
StructuredValue diagnostic_document(const Diagnostic & diagnostic);
[[nodiscard]] Result<std::string> canonical_utf8(const StructuredValue & value);
[[nodiscard]] Result<std::string> content_id(DigestDomain domain, const StructuredValue & value);
[[nodiscard]] Result<void> validate_release(const StructuredValue & release, std::span<const std::string> capture_ids);

} // namespace prologue
