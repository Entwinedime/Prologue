#include "core/legacy/result_bridge.hpp"

#include "core/legacy/json_io.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace prologue {

using Json = nlohmann::json;

Json legacy_json(const StructuredValue & input) {
    return std::visit([]<class T>(const T & value) -> Json {
        if constexpr (std::is_same_v<T, StructuredValue::Array>) {
            auto output = Json::array();
            for (const auto & child : value) output.push_back(legacy_json(child));
            return output;
        } else if constexpr (std::is_same_v<T, StructuredValue::SortedObject>) {
            auto output = Json::object();
            for (const auto & [key, child] : value) output[key] = legacy_json(child);
            return output;
        } else if constexpr (std::is_same_v<T, std::int64_t>) {
            if (value >= 0) return static_cast<std::uint64_t>(value);
            return value;
        } else return value;
    }, input.value);
}

namespace {

template<class T>
T checked(Result<T> result) {
    if (!result) throw DiagnosticError(std::move(result.error()));
    return std::move(*result);
}

} // namespace

JsonValue JsonValue::at(std::string_view key) const { return tree_->at(key); }
JsonValue JsonValue::at(std::size_t index) const { return tree_->at(index); }
bool JsonValue::contains(std::string_view key) const { return tree_->contains(key); }
bool JsonValue::is_null() const { return tree_->is_null(); }
bool JsonValue::is_object() const { return tree_->is_object(); }
std::string_view JsonValue::text() const { return tree_->get_ref<const std::string &>(); }
std::int64_t JsonValue::integer() const {
    if (tree_->is_number_integer() && (!tree_->is_number_unsigned() || tree_->get<std::uint64_t>()
        <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))) return tree_->get<std::int64_t>();
    throw std::invalid_argument("JSON value requires a signed 64-bit integer");
}
bool JsonValue::boolean() const { return tree_->get<bool>(); }
JsonValue::Array JsonValue::array() const {
    const auto & values = tree_->get_ref<const Json::array_t &>();
    return Array({values.data(), values.size()});
}
void JsonValue::Array::Cursor::operator++() {
    --remaining_;
    ++tree_;
}
std::span<const Json> admitted_members(const Json & work) {
    const auto members = work.find("members");
    return members == work.end() ? std::span<const Json>{} : members->get_ref<const Json::array_t &>();
}

Json JsonValue::materialize(std::initializer_list<std::string_view> omit) const {
    if (omit.size() == 0) return *tree_;
    auto result = Json::object();
    for (const auto & [name, value] : tree_->items()) {
        if (std::ranges::find(omit, name) == omit.end()) result[name] = value;
    }
    return result;
}

Parameters read_parameters(const Json & source) {
    if (!source.is_object()) throw std::invalid_argument("parameters must be an object");
    Parameters result;
    for (const auto & [name, value] : source.items()) result.emplace(name, read_integer(value, name));
    return result;
}

StructuredValue structured_json(const Json & value) {
    if (value.is_null()) return {};
    if (value.is_boolean()) return StructuredValue{value.get<bool>()};
    if (value.is_number_integer()) return StructuredValue{JsonValue(value).integer()};
    if (value.is_number_float()) return StructuredValue{value.get<double>()};
    if (value.is_string()) return StructuredValue{value.get<std::string>()};
    if (value.is_array()) {
        StructuredValue::Array array;
        array.reserve(value.size());
        for (const auto & item : value) array.push_back(structured_json(item));
        return StructuredValue{std::move(array)};
    }
    if (!value.is_object()) throw std::invalid_argument("unsupported JSON type");
    StructuredValue::SortedObject object;
    for (const auto & [name, child] : value.items()) object.emplace(name, structured_json(child));
    return StructuredValue{std::move(object)};
}

Json diagnostic_json(const Diagnostic & diagnostic) {
    return {{ "code", error_name(diagnostic.code()) }, { "pointer", diagnostic.pointer() }, { "detail", diagnostic.detail() }};
}

std::int64_t read_integer(const nlohmann::json & value, std::string_view name) {
    if (!value.is_number_integer() || (value.is_number_unsigned() && !std::in_range<std::int64_t>(value.get<std::uint64_t>())))
        throw std::invalid_argument("parameter must be a signed 64-bit integer: " + std::string(name));
    return value.get<std::int64_t>();
}

std::int64_t read_nonnegative_integer(const nlohmann::json & value, std::string_view name) {
    const auto integer = read_integer(value, name);
    if (integer < 0) throw std::invalid_argument("parameter must be nonnegative: " + std::string(name));
    return integer;
}

JsonFile::JsonFile(const std::filesystem::path & path) : value_(read_json(path)) {}

Json read_json(const std::filesystem::path & path) {
    const auto document = checked(JsonDocument::read(path));
    return legacy_json(root_view(document));
}

Json parse_json(std::string_view frame) {
    const auto document = checked(JsonDocument::parse(frame));
    return legacy_json(root_view(document));
}

std::string content_id(DigestDomain domain, const Json & value) {
    return checked(content_id(domain, structured_json(value)));
}

} // namespace prologue
