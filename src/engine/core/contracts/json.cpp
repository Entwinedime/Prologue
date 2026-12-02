#include "core/contracts/json.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <cmath>
#include <fstream>
#include <memory>
#include <type_traits>

#include <yyjson.h>

#include "core/contracts/sha256.hpp"

namespace prologue {
namespace {

Result<StructuredValue> raw_number(std::string_view token, const std::string & pointer) {
    if (token.find_first_of(".eE") == token.npos) {
        std::int64_t value{};
        const auto result = std::from_chars(token.begin(), token.end(), value);
        if (result.ec == std::errc{} && result.ptr == token.end()) return StructuredValue{value};
        return std::unexpected(Diagnostic{ErrorCode::overflow, pointer, "JSON integer outside int64"});
    }
    double value{};
    const auto result = std::from_chars(token.begin(), token.end(), value);
    const auto significand = token.substr(0, token.find_first_of("eE"));
    if (result.ec == std::errc{} && result.ptr == token.end() && std::isfinite(value) &&
            (value != 0 || significand.find_first_of("123456789") == significand.npos))
        return StructuredValue{value};
    return std::unexpected(Diagnostic{ErrorCode::overflow, pointer, "JSON number outside finite binary64 range"});
}

Result<StructuredValue> decode(yyjson_val * node, const std::string & pointer, std::size_t depth, std::size_t & remaining) {
    if (depth > max_json_depth || remaining == 0)
        return std::unexpected(Diagnostic{ErrorCode::limit, pointer, "JSON exceeds depth or node budget"});
    --remaining;
    if (yyjson_is_null(node)) return StructuredValue{};
    if (yyjson_is_bool(node)) return StructuredValue{yyjson_get_bool(node)};
    if (yyjson_is_raw(node)) return raw_number({yyjson_get_raw(node), yyjson_get_len(node)}, pointer);
    if (yyjson_is_str(node)) {
        std::string_view value(yyjson_get_str(node), yyjson_get_len(node));
        if (value.find('\0') != value.npos)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, pointer, "NUL in JSON string"});
        return StructuredValue{std::string(value)};
    }
    if (yyjson_is_arr(node)) {
        const auto count = yyjson_arr_size(node);
        if (count > remaining)
            return std::unexpected(Diagnostic{ErrorCode::limit, pointer, "JSON exceeds node budget"});
        StructuredValue::Array array;
        array.reserve(count);
        auto iter = yyjson_arr_iter_with(node);
        while (auto * child = yyjson_arr_iter_next(&iter)) {
            auto value = decode(child, append_json_pointer(pointer, std::to_string(array.size())), depth + 1, remaining);
            if (!value) return value;
            array.push_back(std::move(*value));
        }
        return StructuredValue{std::move(array)};
    }
    StructuredValue::SortedObject object;
    auto iter = yyjson_obj_iter_with(node);
    while (auto * name = yyjson_obj_iter_next(&iter)) {
        const std::string_view key(yyjson_get_str(name), yyjson_get_len(name));
        const auto child_pointer = append_json_pointer(pointer, key);
        if (depth >= max_json_depth || remaining == 0)
            return std::unexpected(Diagnostic{ErrorCode::limit, child_pointer, "JSON exceeds depth or node budget"});
        --remaining;
        if (key.find('\0') != key.npos || object.contains(key))
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, child_pointer, "duplicate or NUL JSON key"});
        auto value = decode(yyjson_obj_iter_get_val(name), child_pointer, depth + 1, remaining);
        if (!value) return value;
        object.emplace(key, std::move(*value));
    }
    return StructuredValue{std::move(object)};
}

Result<void> quoted(std::string & out, std::string_view input) {
    constexpr std::string_view hex = "0123456789abcdef";
    // Validate UTF-8 at the writer boundary as values can also be constructed in memory.
    for (std::size_t i = 0; i < input.size();) {
        const auto lead = static_cast<unsigned char>(input[i++]);
        if (lead < 0x80) {
            if (!lead) return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "NUL in JSON string"});
            continue;
        }
        const auto count = lead < 0xe0 ? 1u : lead < 0xf0 ? 2u : 3u;
        if (lead < 0xc2 || lead > 0xf4 || count > input.size() - i)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "invalid UTF-8 in JSON string"});
        const auto second = static_cast<unsigned char>(input[i]);
        if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0) ||
            (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90))
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "invalid UTF-8 in JSON string"});
        for (unsigned j = 0; j < count; ++j) {
            if ((static_cast<unsigned char>(input[i++]) & 0xc0) != 0x80)
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "invalid UTF-8 in JSON string"});
        }
    }
    out += '"';
    for (const auto byte : input) {
        switch (byte) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (const auto code = static_cast<unsigned char>(byte); code < 0x20) {
                out += "\\u00";
                out += hex[code >> 4];
                out += hex[code & 15];
            } else out += byte;
        }
    }
    out += '"';
    return {};
}

void canonical_real(std::string & out, double number) {
    if (number >= -0x1p63 && number < 0x1p63 && std::trunc(number) == number) {
        out += std::to_string(static_cast<std::int64_t>(number));
        return;
    }
    if (number < 0) out += '-';
    std::array<char, 64> bytes{};
    const auto result = std::to_chars(bytes.data(), bytes.data() + bytes.size(), std::abs(number), std::chars_format::scientific);
    const std::string_view shortest(bytes.data(), result.ptr);
    const auto marker = shortest.find('e');
    std::string digits(shortest.substr(0, marker));
    if (const auto dot = digits.find('.'); dot != digits.npos) digits.erase(dot, 1);
    auto exponent = shortest.substr(marker + 1);
    if (exponent.front() == '+') exponent.remove_prefix(1);
    int power{};
    std::from_chars(exponent.begin(), exponent.end(), power);
    if (power < -4 || power >= 16) {
        out += digits[0];
        if (digits.size() > 1) {
            out += '.';
            out += digits.substr(1);
        }
        out += 'e';
        out += std::to_string(power);
        return;
    }
    const int point = power + 1;
    if (point <= 0) {
        out += "0.";
        out.append(static_cast<std::size_t>(-point), '0');
        out += digits;
    } else {
        const auto boundary = static_cast<std::size_t>(point);
        out += digits.substr(0, boundary);
        if (boundary < digits.size()) {
            out += '.';
            out += digits.substr(boundary);
        } else {
            out.append(boundary - digits.size(), '0');
        }
    }
}

Result<void> encode(std::string & out, const StructuredValue & value, bool canonical, std::size_t depth,
                    std::size_t & remaining) {
    if (depth > max_json_depth || remaining == 0)
        return std::unexpected(Diagnostic{ErrorCode::limit, "", "JSON exceeds depth or node budget"});
    --remaining;
    return std::visit([&]<class T>(const T & item) -> Result<void> {
        if constexpr (std::is_same_v<T, std::nullptr_t>) out += "null";
        else if constexpr (std::is_same_v<T, bool>) out += item ? "true" : "false";
        else if constexpr (std::is_same_v<T, std::int64_t>) out += std::to_string(item);
        else if constexpr (std::is_same_v<T, double>) {
            if (!std::isfinite(item))
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "nonfinite JSON number"});
            if (canonical) canonical_real(out, item);
            else {
                std::array<char, 64> bytes{};
                const auto result = std::to_chars(bytes.data(), bytes.data() + bytes.size(), item, std::chars_format::general);
                const std::string_view token(bytes.data(), result.ptr);
                out += token;
                if (token.find_first_of(".eE") == token.npos) out += ".0";
            }
        } else if constexpr (std::is_same_v<T, std::string>) {
            if (auto status = quoted(out, item); !status) return status;
        } else {
            constexpr bool array = std::is_same_v<T, StructuredValue::Array>;
            out += array ? '[' : '{';
            bool first = true;
            for (const auto & entry : item) {
                if (!first) out += ',';
                first = false;
                if constexpr (array) {
                    if (auto status = encode(out, entry, canonical, depth + 1, remaining); !status) return status;
                } else {
                    if (remaining == 0)
                        return std::unexpected(Diagnostic{ErrorCode::limit, "", "JSON exceeds node budget"});
                    --remaining;
                    if (auto status = quoted(out, entry.first); !status) return status;
                    out += ':';
                    if (auto status = encode(out, entry.second, canonical, depth + 1, remaining); !status) return status;
                }
            }
            out += array ? ']' : '}';
        }
        if (out.size() > max_json_bytes)
            return std::unexpected(Diagnostic{ErrorCode::limit, "", "JSON exceeds byte budget"});
        return {};
    }, value.value);
}

Result<std::string> serialize(const StructuredValue & value, bool canonical) {
    std::string output;
    std::size_t remaining = max_json_nodes;
    if (auto status = encode(output, value, canonical, 0, remaining); !status)
        return std::unexpected(std::move(status.error()));
    return output;
}

bool digest_shape(std::string_view digest) {
    return digest.size() == 64 && digest.find_first_not_of("0123456789abcdef") == digest.npos;
}

bool release_preimage(const StructuredValue & value) {
    constexpr std::array<std::string_view, 5> digest_fields {"structure_id", "performance_id", "sglang_contract_digest",
                                                   "cost_families_digest", "engine_binary_digest"};
    if (!value.is_object() || value.size() != std::size(digest_fields) + 2) return false;
    const auto * revision = value.find("abi_revision");
    const auto * captures = value.find("capture_ids");
    if (!revision || !captures || !captures->is_array()) return false;
    const auto * text = std::get_if<std::string>(&revision->value);
    if (!text || text->empty()) return false;
    for (const auto name : digest_fields) {
        const auto * field = value.find(name);
        const auto * digest = field ? std::get_if<std::string>(&field->value) : nullptr;
        if (!digest || !digest_shape(*digest)) return false;
    }
    std::string_view previous;
    for (const auto & field : captures->elements()) {
        const auto * digest = std::get_if<std::string>(&field.value);
        if (!digest || !digest_shape(*digest) || *digest <= previous) return false;
        previous = *digest;
    }
    return true;
}

} // namespace

StructuredValue::StructuredValue(std::initializer_list<SortedObject::value_type> fields) : value(SortedObject{}) {
    for (const auto & field : fields) {
        const bool inserted = members().insert(field).second;
        assert(inserted);
        (void)inserted;
    }
}

std::string StructuredValue::diagnostic_text() const {
    auto text = wire_json(*this);
    return text ? *std::move(text) : std::string{};
}

void StructuredValue::push_back(StructuredValue item) {
    elements().push_back(std::move(item));
}

const StructuredValue * StructuredValue::find(std::string_view key) const {
    if (!is_object()) return nullptr;
    const auto found = members().find(key);
    return found == members().end() ? nullptr : &found->second;
}

const StructuredValue & StructuredValue::at(std::string_view key) const {
    if (const auto * field = find(key)) return *field;
    return members().at(std::string(key));
}

bool StructuredValue::operator<(const StructuredValue & other) const {
    if (value.index() != other.value.index()) return value.index() < other.value.index();
    return std::visit([&]<class T>(const T & left) {
        if constexpr (std::same_as<T, std::nullptr_t>) return false;
        else return left < std::get<T>(other.value);
    }, value);
}

Result<JsonDocument> JsonDocument::parse(std::string_view input, std::int64_t * root_request_id) {
    if (root_request_id) *root_request_id = 0;
    if (input.size() > max_json_bytes)
        return std::unexpected(Diagnostic{ErrorCode::limit, "", "JSON exceeds byte budget"});
    yyjson_read_err error{};
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> document(
        yyjson_read_opts(const_cast<char *>(input.data()), input.size(), YYJSON_READ_NUMBER_AS_RAW, nullptr, &error),
        yyjson_doc_free);
    if (!document)
        return std::unexpected(Diagnostic{ErrorCode::invalid_json, "", std::string(error.msg) + " at byte " + std::to_string(error.pos)});
    auto * node = yyjson_doc_get_root(document.get());
    if (root_request_id && yyjson_is_obj(node)) {
        auto fields = yyjson_obj_iter_with(node);
        bool seen = false;
        for (auto * key = yyjson_obj_iter_next(&fields); key; key = yyjson_obj_iter_next(&fields)) {
            if (std::string_view(yyjson_get_str(key), yyjson_get_len(key)) != "id") continue;
            auto * id = yyjson_obj_iter_get_val(key);
            if (seen || !yyjson_is_raw(id)) {
                *root_request_id = 0;
                break;
            }
            seen = true;
            const auto * begin = yyjson_get_raw(id);
            const auto * end = begin + yyjson_get_len(id);
            std::int64_t value{};
            const auto parsed = std::from_chars(begin, end, value);
            if (parsed.ec == std::errc{} && parsed.ptr == end && value > 0) *root_request_id = value;
        }
    }
    std::size_t remaining = max_json_nodes;
    auto root = decode(node, "", 0, remaining);
    if (!root) return std::unexpected(std::move(root.error()));
    return JsonDocument(std::move(*root));
}

Result<std::string> read_json_bytes(const std::filesystem::path & path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot open JSON " + path.string()});
    std::string bytes;
    std::array<char, 8192> buffer{};
    while (stream.read(buffer.data(), buffer.size()) || stream.gcount()) {
        bytes.append(buffer.data(), static_cast<std::size_t>(stream.gcount()));
        if (bytes.size() > max_json_bytes)
            return std::unexpected(Diagnostic{ErrorCode::limit, "", "JSON exceeds byte budget: " + path.string()});
    }
    if (stream.bad()) return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot read JSON " + path.string()});
    return bytes;
}

Result<JsonDocument> JsonDocument::read(const std::filesystem::path & path) {
    return read_json_bytes(path).and_then([](const std::string & bytes) { return parse(bytes); });
}

const StructuredValue & root_view(const JsonDocument & document) noexcept { return *document.root_; }
Result<std::string> wire_json(const StructuredValue & value) { return serialize(value, false); }
Result<std::string> canonical_utf8(const StructuredValue & value) { return serialize(value, true); }

StructuredValue diagnostic_document(const Diagnostic & diagnostic) {
    return {{"code", error_name(diagnostic.code())}, {"pointer", diagnostic.pointer()}, {"detail", diagnostic.detail()}};
}

Result<std::string> content_id(DigestDomain domain, const StructuredValue & value) {
    constexpr std::array<std::string_view, 11> names {"template", "template-frame", "interface", "layout", "action", "primitive",
                                          "work", "manifest", "release", "build-step", "shared"};
    const auto index = static_cast<std::size_t>(domain);
    if (index >= std::size(names)) return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "unknown digest domain"});
    if (domain == DigestDomain::manifest) {
        const auto * kind = value.find("kind");
        const auto * name = kind ? std::get_if<std::string>(&kind->value) : nullptr;
        if (!name || name->empty())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/kind", "manifest requires a nonempty string kind"});
    }
    if (domain == DigestDomain::release && !release_preimage(value))
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/preimage", "invalid release digest preimage"});
    const auto encoded = canonical_utf8(value);
    if (!encoded) return std::unexpected(encoded.error());
    return sha256("prologue." + std::string(names[index]) + ".v2:" + *encoded);
}

Result<void> validate_release(const StructuredValue & release, std::span<const std::string> capture_ids) {
    if (!release.is_object() || release.size() != 2 || !release.contains("release_id") || !release.contains("preimage"))
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "release requires release_id and preimage"});
    const auto preimage = JsonCursor(release).field("preimage");
    if (!preimage) return std::unexpected(preimage.error());
    const auto digest = content_id(DigestDomain::release, preimage->value());
    if (!digest) return std::unexpected(digest.error());
    if (*release.find("release_id") != StructuredValue(*digest))
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/release_id", "release digest mismatch"});
    const auto actual = preimage->read<std::vector<std::string>>("capture_ids");
    if (!actual) return std::unexpected(actual.error());
    if (!std::ranges::equal(*actual, capture_ids))
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/preimage/capture_ids", "release capture closure differs"});
    return {};
}

Result<JsonCursor> JsonCursor::field(std::string_view key) const {
    auto found = optional_field(key);
    if (!found) return std::unexpected(std::move(found.error()));
    if (!*found)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, append_json_pointer(pointer_, key), "missing required field"});
    return std::move(**found);
}

Result<std::optional<JsonCursor>> JsonCursor::optional_field(std::string_view key) const {
    const auto * fields = std::get_if<StructuredValue::SortedObject>(&value_->value);
    if (!fields) return std::unexpected(Diagnostic{ErrorCode::invalid_value, pointer_, "expected an object"});
    const auto found = fields->find(key);
    if (found == fields->end()) return std::nullopt;
    return JsonCursor(found->second, append_json_pointer(pointer_, key));
}

Result<JsonCursor> JsonCursor::element(std::size_t index) const {
    const auto * items = std::get_if<StructuredValue::Array>(&value_->value);
    if (!items) return std::unexpected(Diagnostic{ErrorCode::invalid_value, pointer_, "expected an array"});
    auto pointer = append_json_pointer(pointer_, std::to_string(index));
    if (index >= items->size())
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, std::move(pointer), "array index out of range"});
    return JsonCursor((*items)[index], std::move(pointer));
}


template Result<bool> JsonCursor::read<bool>() const;
template Result<std::int64_t> JsonCursor::read<std::int64_t>() const;
template Result<std::size_t> JsonCursor::read<std::size_t>() const;
template Result<double> JsonCursor::read<double>() const;
template Result<std::string> JsonCursor::read<std::string>() const;
template Result<std::vector<std::string>> JsonCursor::read<std::vector<std::string>>() const;
template Result<std::vector<std::size_t>> JsonCursor::read<std::vector<std::size_t>>() const;
template Result<std::set<std::string>> JsonCursor::read<std::set<std::string>>() const;
template Result<std::set<std::size_t>> JsonCursor::read<std::set<std::size_t>>() const;
template Result<std::map<std::string, std::int64_t>> JsonCursor::read<std::map<std::string, std::int64_t>>() const;

template Result<bool> JsonCursor::read<bool>(std::string_view) const;
template Result<std::int64_t> JsonCursor::read<std::int64_t>(std::string_view) const;
template Result<std::size_t> JsonCursor::read<std::size_t>(std::string_view) const;
template Result<double> JsonCursor::read<double>(std::string_view) const;
template Result<std::string> JsonCursor::read<std::string>(std::string_view) const;
template Result<std::vector<std::string>> JsonCursor::read<std::vector<std::string>>(std::string_view) const;
template Result<std::vector<std::size_t>> JsonCursor::read<std::vector<std::size_t>>(std::string_view) const;
template Result<std::set<std::string>> JsonCursor::read<std::set<std::string>>(std::string_view) const;
template Result<std::set<std::size_t>> JsonCursor::read<std::set<std::size_t>>(std::string_view) const;
template Result<std::map<std::string, std::int64_t>> JsonCursor::read<std::map<std::string, std::int64_t>>(std::string_view) const;

} // namespace prologue
