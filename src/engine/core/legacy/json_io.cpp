#include "core/legacy/result_bridge.hpp"

#include "core/legacy/json_io.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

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

class FileDescriptor {
public:
    FileDescriptor(const std::filesystem::path & path, int flags) : value_(open(path.c_str(), flags | O_CLOEXEC)) {
        if (value_ < 0) throw std::system_error(errno, std::generic_category(), path.string());
    }
    FileDescriptor(const FileDescriptor &) = delete;
    FileDescriptor & operator=(const FileDescriptor &) = delete;
    ~FileDescriptor() { close(value_); }

    int get() const noexcept { return value_; }

    void sync() const {
        while (fsync(value_) != 0) {
            if (errno != EINTR) throw std::system_error(errno, std::generic_category(), "fsync");
        }
    }

    bool regular() const {
        struct stat metadata{};
        return fstat(value_, &metadata) == 0 && S_ISREG(metadata.st_mode);
    }

    std::size_t read_chunk(char * buffer, std::size_t size) const {
        std::size_t total = 0;
        while (total < size) {
            const auto count = read(value_, buffer + total, size - total);
            if (count < 0) {
                if (errno == EINTR) continue;
                throw std::system_error(errno, std::generic_category(), "publication verification read");
            }
            if (count == 0) break;
            total += static_cast<std::size_t>(count);
        }
        return total;
    }

private:
    int value_;
};

bool identical_files(const std::filesystem::path & first, const std::filesystem::path & second) {
    const FileDescriptor input(first, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    const FileDescriptor output(second, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (!input.regular() || !output.regular()) return false;
    char a[8192], b[8192];
    while (true) {
        const auto left = input.read_chunk(a, sizeof(a));
        const auto right = output.read_chunk(b, sizeof(b));
        if (left != right || !std::equal(a, a + left, b)) return false;
        if (left < sizeof(a)) return true;
    }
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

void Publication::append(const nlohmann::json & record) {
    append_bytes(checked(wire_json(structured_json(record))) + '\n');
}

void Publication::append_bytes(std::string_view bytes) {
    if (const auto result = written_.update(bytes); !result) throw DiagnosticError(result.error());
    stream_.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

void Publication::write(const nlohmann::json & last) {
    append(last);
    publish();
}

void Publication::encode(const std::function<void(std::ostream &)> & output) {
    std::ostringstream encoded;
    encoded.exceptions(std::ios::badbit | std::ios::failbit);
    output(encoded);
    if (encoded.view().size() >= max_json_bytes)
        throw DiagnosticError({ErrorCode::limit, "", "JSON publication exceeds byte budget"});
    encoded << '\n';
    append_bytes(encoded.view());
    publish();
}

void Publication::publish() {
    stream_.close();

    const FileDescriptor pending(temporary_, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (!pending.regular()) throw DiagnosticError({ErrorCode::io, "", "publication temporary is not a regular file"});
    Sha256 readback;
    char buffer[8192];
    while (const auto count = pending.read_chunk(buffer, sizeof(buffer))) {
        if (const auto result = readback.update({buffer, count}); !result) throw DiagnosticError(result.error());
    }
    if (checked(readback.finalize()) != checked(written_.finalize()))
        throw DiagnosticError({ErrorCode::io, "", "publication readback digest mismatch"});
    pending.sync();
    if (link(temporary_.c_str(), destination_.c_str()) != 0) {
        if (errno != EEXIST)
            throw std::system_error(errno, std::generic_category(), destination_.string());
        try {
            if (!identical_files(temporary_, destination_))
                throw DiagnosticError({ErrorCode::conflict, "", "publication content conflict at " + destination_.string()});
        } catch (const std::system_error &) {
            throw DiagnosticError({ErrorCode::conflict, "", "publication path conflict at " + destination_.string()});
        }
    }
    const auto parent = destination_.parent_path();
    FileDescriptor(parent.empty() ? "." : parent, O_RDONLY | O_DIRECTORY).sync();
}

} // namespace prologue
