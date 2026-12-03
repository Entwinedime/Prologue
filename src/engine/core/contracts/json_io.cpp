#include "core/contracts/json_io.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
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

bool JsonValue::is_string() const { return tree_ ? tree_->is_string() : yyjson_is_str(static_cast<yyjson_val *>(wire_)); }

bool JsonValue::is_boolean() const { return tree_ ? tree_->is_boolean() : yyjson_is_bool(static_cast<yyjson_val *>(wire_)); }

bool JsonValue::is_array() const { return tree_ ? tree_->is_array() : yyjson_is_arr(static_cast<yyjson_val *>(wire_)); }

std::map<std::string_view, JsonValue> JsonValue::object() const {
    std::map<std::string_view, JsonValue> result;
    if (tree_) {
        for (const auto & [name, value] : tree_->get_ref<const Json::object_t &>()) result.emplace(name, JsonValue(value));
    }
    else {
        if (!is_object()) throw std::invalid_argument("JSON value requires an object");
        auto fields = yyjson_obj_iter_with(static_cast<yyjson_val *>(wire_));
        while (auto * key = yyjson_obj_iter_next(&fields)) result.insert_or_assign(prologue::text(key), JsonValue(yyjson_obj_iter_get_val(key)));
    }
    return result;
}

std::string JsonValue::wire_json() const {
    if (tree_) return tree_->dump();
    std::size_t size = 0;
    std::unique_ptr<char, decltype(&std::free)> serialized(yyjson_val_write(static_cast<yyjson_val *>(wire_), 0, &size), std::free);
    if (!serialized) throw std::runtime_error("cannot retain JSON wire value");
    return std::string(serialized.get(), size);
}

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

JsonFile::JsonFile(std::string_view wire, Input) {
    yyjson_read_err error{};
    document_.reset(yyjson_read_opts(const_cast<char *>(wire.data()), wire.size(), YYJSON_READ_BIGNUM_AS_RAW, nullptr, &error));
    if (!document_) throw std::invalid_argument("invalid JSON at " + std::to_string(error.pos) + ": " + error.msg);
}

JsonValue JsonFile::root() const { return JsonValue(yyjson_doc_get_root(static_cast<yyjson_doc *>(document_.get()))); }

void JsonFile::Release::operator()(void * document) const { yyjson_doc_free(static_cast<yyjson_doc *>(document)); }

nlohmann::json read_json(const std::filesystem::path & path) {
    return JsonFile(path).root().materialize();
}

Json parse_json(std::string_view frame) { return JsonFile(frame, JsonFile::Input::Wire).root().materialize(); }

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

std::vector<Request> read_requests(const nlohmann::json & source) {
    if (!source.is_array() || source.empty()) throw std::invalid_argument("serving needs a nonempty request array");
    constexpr std::array fields{ "id", "arrival_ns", "prompt_tokens", "output_tokens", "prefix_id" };
    std::vector<Request> requests;
    for (const auto & request : source) {
        for (const auto & [name, _] : request.items()) {
            if (std::ranges::find(fields, name) == fields.end()) throw std::invalid_argument("request has unsupported field: " + name);
        }
        requests.push_back({ request.at("id").get<std::string>(),
                             read_integer(request.at("arrival_ns"), "arrival_ns"),
                             read_integer(request.at("prompt_tokens"), "prompt_tokens"),
                             read_integer(request.at("output_tokens"), "output_tokens") });
        if (request.contains("prefix_id")) requests.back().prefix_id = request.at("prefix_id").get<std::string>();
    }

    // Stable arrival order gives both simulation and recorded batches the same request identities.
    std::stable_sort(requests.begin(), requests.end(), [](const Request & left, const Request & right) { return left.arrival_ns < right.arrival_ns; });
    std::set<std::string> identities;
    for (const auto & request : requests) {
        if (request.id.empty() || !identities.insert(request.id).second) throw std::invalid_argument("request IDs must be nonempty and unique");
        if (request.arrival_ns < 0 || request.prompt_tokens <= 0 || request.output_tokens <= 0)
            throw std::invalid_argument("request needs nonnegative arrival and positive token lengths: " + request.id);
        if (request.output_tokens - 1 > std::numeric_limits<std::int64_t>::max() - request.prompt_tokens)
            throw std::invalid_argument("request token length overflows: " + request.id);
    }
    return requests;
}

Parameters read_parameters(const Json & source) {
    if (!source.is_object()) throw std::invalid_argument("parameters must be an object");

    Parameters result;
    for (const auto & [name, value] : source.items()) result.emplace(name, read_integer(value, name));
    return result;
}

Expression read_expression(const Json & value) {
    if (value.is_number_integer()) return Expression(read_integer(value, "expression"));
    if (value.is_string()) return Expression(value.get<std::string>());

    const auto & terms = value.get_ref<const Json::array_t &>();
    if (terms.empty()) throw std::invalid_argument("invalid expression arity");
    const auto & name = terms.front().get_ref<const std::string &>();
    const auto op = std::ranges::find(expression_op_names, name);
    if (op == expression_op_names.end()) throw std::invalid_argument("unknown expression operator: " + name);
    std::vector<Expression> arguments;
    arguments.reserve(terms.size() - 1);
    for (std::size_t i = 1; i < terms.size(); ++i) arguments.push_back(read_expression(terms[i]));
    return Expression::make(static_cast<ExpressionOp>(op - expression_op_names.begin()), std::move(arguments));
}

Json expression_json(const Expression & expression) {
    if (const auto * constant = std::get_if<std::int64_t>(&expression.value())) return *constant;
    if (const auto * parameter = std::get_if<std::string>(&expression.value())) return *parameter;

    const auto & operation = std::get<Expression::Operation>(expression.value());
    auto result = Json::array({ expression_op_names[static_cast<std::size_t>(operation.op)] });
    for (const auto & argument : operation.arguments) result.push_back(expression_json(argument));
    if (expression.swaps_arguments()) std::swap(result[1], result[2]);
    return result;
}

Json expression_json(const Expression & expression, const std::map<std::string, Expression> & arguments) {
    return expression_json(arguments.empty() ? expression : expression.substitute(arguments));
}

namespace {

void append_key_string(std::string & output, std::string_view value) {
    constexpr std::string_view hex = "0123456789abcdef";
    output += '"';
    for (const auto byte : value) {
        switch (byte) {
        case '"':
            output += "\\\"";
            break;
        case '\\':
            output += "\\\\";
            break;
        case '\b':
            output += "\\b";
            break;
        case '\f':
            output += "\\f";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        case '\t':
            output += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(byte) < 0x20) {
                output += "\\u00";
                output += hex[static_cast<unsigned char>(byte) >> 4];
                output += hex[static_cast<unsigned char>(byte) & 0xf];
            }
            else output += byte;
        }
    }
    output += '"';
}

template <class Number> void append_number(std::string & output, Number number) {
    std::array<char, 40> buffer;
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number);
    if (result.ec != std::errc{}) throw std::logic_error("cannot format comparison number");
    output.append(buffer.data(), result.ptr);
    if constexpr (std::is_same_v<Number, double>) {
        if (std::string_view(buffer.data(), static_cast<std::size_t>(result.ptr - buffer.data())).find_first_of(".e") == std::string_view::npos) output += ".0";
    }
}

void append_object_key(std::string & output, const std::map<std::string_view, JsonValue> & fields, std::string_view replaced = {},
                       const CanonicalJson & replacement = {}) {
    output += '{';
    bool first = true;
    for (const auto & [name, field] : fields) {
        if (!std::exchange(first, false)) output += ',';
        append_key_string(output, name);
        output += ':';
        if (!replacement.empty() && name == replaced) output += replacement.raw;
        else field.append_comparison_key(output);
    }
    output += '}';
}

void append_real_key(std::string & output, double number) {
    if (!std::isfinite(number)) output += "null";
    else if (std::trunc(number) == number && number >= -0x1p63 && number < 0x1p63) append_number(output, static_cast<std::int64_t>(number));
    else append_number(output, number);
}

} // namespace

void JsonValue::append_comparison_key(std::string & output) const {
    if (is_object()) append_object_key(output, object());
    else if (is_array()) {
        output += '[';
        bool first = true;
        for (const auto value : array()) {
            if (!std::exchange(first, false)) output += ',';
            value.append_comparison_key(output);
        }
        output += ']';
    }
    else if (is_string()) append_key_string(output, text());
    else if (tree_) {
        if (tree_->is_number_unsigned()) append_number(output, tree_->get<std::uint64_t>());
        else if (tree_->is_number_integer()) append_number(output, tree_->get<std::int64_t>());
        else if (tree_->is_number_float()) append_real_key(output, tree_->get<double>());
        else if (tree_->is_boolean()) output += tree_->get<bool>() ? "true" : "false";
        else output += "null";
    }
    else {
        auto * value = static_cast<yyjson_val *>(wire_);
        if (yyjson_is_uint(value)) append_number(output, yyjson_get_uint(value));
        else if (yyjson_is_sint(value)) append_number(output, yyjson_get_sint(value));
        else if (yyjson_is_real(value)) append_real_key(output, yyjson_get_real(value));
        else if (yyjson_is_bool(value)) output += yyjson_get_bool(value) ? "true" : "false";
        else if (yyjson_is_raw(value)) JsonValue(materialize()).append_comparison_key(output);
        else output += "null";
    }
}

CanonicalJson canonical_json(const Json & source) {
    CanonicalJson result;
    JsonValue(source).append_comparison_key(result.raw);
    return result;
}

CanonicalJson canonical_object(const std::map<std::string_view, JsonValue> & fields, std::string_view replaced, const CanonicalJson & replacement) {
    CanonicalJson result;
    append_object_key(result.raw, fields, replaced, replacement);
    return result;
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
