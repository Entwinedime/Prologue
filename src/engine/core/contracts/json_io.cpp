#include "core/contracts/json_io.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>
#include <openssl/sha.h>
#include <unistd.h>
#include <yyjson.h>

namespace prologue {
namespace {

using Json = nlohmann::json;
using Omit = std::initializer_list<std::string_view>;

std::string_view text(yyjson_val * value) {
    if (!yyjson_is_str(value)) throw std::invalid_argument("JSON value requires a string");
    return { yyjson_get_str(value), yyjson_get_len(value) };
}

yyjson_val * member(void * object, std::string_view name) {
    auto fields = yyjson_obj_iter_with(static_cast<yyjson_val *>(object));
    yyjson_val * result = nullptr;
    while (auto * key = yyjson_obj_iter_next(&fields)) {
        // Match the canonical reader's last-value semantics for repeated keys.
        if (text(key) == name) result = yyjson_obj_iter_get_val(key);
    }
    return result;
}

Json tree(yyjson_val * value, Omit omit = {}) {
    if (yyjson_is_obj(value)) {
        Json::object_t result;
        auto fields = yyjson_obj_iter_with(value);
        while (auto * key = yyjson_obj_iter_next(&fields)) {
            const auto name = text(key);
            if (std::ranges::find(omit, name) == omit.end())
                result.insert_or_assign(std::string(name), tree(yyjson_obj_iter_get_val(key)));
        }
        return result;
    }
    if (yyjson_is_arr(value)) {
        Json::array_t result;
        result.reserve(yyjson_arr_size(value));
        auto values = yyjson_arr_iter_with(value);
        while (auto * entry = yyjson_arr_iter_next(&values)) result.push_back(tree(entry));
        return result;
    }
    if (yyjson_is_str(value)) return text(value);
    if (yyjson_is_uint(value)) return yyjson_get_uint(value);
    if (yyjson_is_sint(value)) return yyjson_get_sint(value);
    if (yyjson_is_real(value)) return yyjson_get_real(value);
    if (yyjson_is_bool(value)) return yyjson_get_bool(value);
    if (yyjson_is_raw(value)) return Json::parse(std::string_view(yyjson_get_raw(value), yyjson_get_len(value)));
    return nullptr;
}

} // namespace

JsonValue JsonValue::at(std::string_view key) const {
    if (tree_) return tree_->at(key);
    if (auto * value = member(wire_, key)) return JsonValue(value);
    throw std::out_of_range("missing JSON field: " + std::string(key));
}

JsonValue JsonValue::at(std::size_t index) const {
    if (tree_) return tree_->at(index);
    if (auto * value = yyjson_arr_get(static_cast<yyjson_val *>(wire_), index)) return JsonValue(value);
    throw std::out_of_range("missing JSON array coordinate: " + std::to_string(index));
}

bool JsonValue::contains(std::string_view key) const {
    return tree_ ? tree_->contains(key) : member(wire_, key) != nullptr;
}

bool JsonValue::is_null() const { return tree_ ? tree_->is_null() : yyjson_is_null(static_cast<yyjson_val *>(wire_)); }
bool JsonValue::is_object() const { return tree_ ? tree_->is_object() : yyjson_is_obj(static_cast<yyjson_val *>(wire_)); }

std::string_view JsonValue::text() const {
    return tree_ ? tree_->get_ref<const std::string &>() : prologue::text(static_cast<yyjson_val *>(wire_));
}

std::int64_t JsonValue::integer() const {
    if (tree_) {
        if (tree_->is_number_integer() && (!tree_->is_number_unsigned() || tree_->get<std::uint64_t>()
            <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))) return tree_->get<std::int64_t>();
    } else {
        auto * value = static_cast<yyjson_val *>(wire_);
        if (yyjson_is_sint(value)) return yyjson_get_sint(value);
        if (yyjson_is_uint(value) && yyjson_get_uint(value) <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return static_cast<std::int64_t>(yyjson_get_uint(value));
    }
    throw std::invalid_argument("JSON value requires a signed 64-bit integer");
}

bool JsonValue::boolean() const {
    if (tree_) return tree_->get<bool>();
    auto * value = static_cast<yyjson_val *>(wire_);
    if (!yyjson_is_bool(value)) throw std::invalid_argument("JSON value requires a boolean");
    return yyjson_get_bool(value);
}

JsonValue::Array JsonValue::array() const {
    if (tree_) {
        const auto & values = tree_->get_ref<const Json::array_t &>();
        return Array({nullptr, values.data(), values.size()});
    }
    auto * value = static_cast<yyjson_val *>(wire_);
    if (!yyjson_is_arr(value)) throw std::invalid_argument("JSON value requires an array");
    return Array({yyjson_arr_get_first(value), nullptr, yyjson_arr_size(value)});
}

void JsonValue::Array::Cursor::operator++() {
    --remaining_;
    if (tree_) ++tree_;
    else if (remaining_) wire_ = unsafe_yyjson_get_next(static_cast<yyjson_val *>(wire_));
}

Json JsonValue::materialize(Omit omit) const {
    if (!tree_) return tree(static_cast<yyjson_val *>(wire_), omit);
    if (omit.size() == 0) return *tree_;
    Json result = Json::object();
    for (const auto & [name, value] : tree_->items()) {
        if (std::ranges::find(omit, name) == omit.end()) result[name] = value;
    }
    return result;
}

JsonFile::JsonFile(const std::filesystem::path & path) {
    yyjson_read_err error{};
    document_.reset(yyjson_read_file(path.c_str(), YYJSON_READ_BIGNUM_AS_RAW, nullptr, &error));
    if (!document_) throw std::invalid_argument("cannot read JSON " + path.string() + " at " + std::to_string(error.pos) + ": " + error.msg);
}

JsonValue JsonFile::root() const { return JsonValue(yyjson_doc_get_root(static_cast<yyjson_doc *>(document_.get()))); }

void JsonFile::Release::operator()(void * document) const { yyjson_doc_free(static_cast<yyjson_doc *>(document)); }

nlohmann::json read_json(const std::filesystem::path & path) {
    return JsonFile(path).root().materialize();
}

Json parse_json(std::string_view frame) {
    yyjson_read_err error{};
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> document(
        yyjson_read_opts(const_cast<char *>(frame.data()), frame.size(), YYJSON_READ_BIGNUM_AS_RAW, nullptr, &error),
        yyjson_doc_free);
    if (!document) throw std::invalid_argument("invalid JSON at " + std::to_string(error.pos) + ": " + error.msg);
    return tree(yyjson_doc_get_root(document.get()));
}

std::string sha256(std::string_view bytes) {
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest;
    if (!SHA256(reinterpret_cast<const unsigned char *>(bytes.data()), bytes.size(), digest.data()))
        throw std::runtime_error("cannot compute SHA-256");

    constexpr std::string_view hex = "0123456789abcdef";
    std::string key;
    key.reserve(2 * digest.size());
    for (const auto byte : digest) {
        key += hex[byte >> 4];
        key += hex[byte & 15];
    }
    return key;
}

Publication::Publication(std::filesystem::path destination) : destination_(std::move(destination)) {
    if (!destination_.parent_path().empty()) std::filesystem::create_directories(destination_.parent_path());
    static std::atomic<unsigned long> sequence{};

    // Exclusive creation also handles temporary files left by a previous process with the same PID.
    do {
        temporary_ = destination_.string() + ".tmp." + std::to_string(getpid()) + "." + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));
        stream_.open(temporary_, std::ios::out | std::ios::noreplace);
    } while (!stream_ && errno == EEXIST);
    stream_.exceptions(std::ios::badbit | std::ios::failbit);
}

Publication::~Publication() {
    std::error_code ignored;
    std::filesystem::remove(temporary_, ignored);
}

void Publication::append(const nlohmann::json & record) { stream_ << record << '\n'; }

void Publication::write(const nlohmann::json & last) {
    append(last);
    publish();
}

void Publication::encode(const std::function<void(std::ostream &)> & output) {
    output(stream_);
    stream_ << '\n';
    publish();
}

void Publication::publish() {
    stream_.close();

    // A same-directory hard link publishes the closed file without replacing a prior destination.
    std::filesystem::create_hard_link(temporary_, destination_);
}

} // namespace prologue
