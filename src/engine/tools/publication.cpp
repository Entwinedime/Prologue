#include "tools/publication.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace prologue {
namespace {

std::unexpected<Diagnostic> io_error(std::string operation, int error = errno) {
    return std::unexpected(Diagnostic{ErrorCode::io, "", std::move(operation) + ": " + std::generic_category().message(error)});
}

template<class Operation>
auto interrupted(Operation operation) {
    decltype(operation()) result;
    do { result = operation(); } while (result == -1 && errno == EINTR);
    return result;
}

Result<void> write_all(int fd, std::string_view bytes) {
    while (!bytes.empty()) {
        const auto count = interrupted([&] { return ::write(fd, bytes.data(), bytes.size()); });
        if (count <= 0) return io_error("write staged output", count == 0 ? EIO : errno);
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
    return {};
}

Result<void> sync_file(int fd, const char * operation) {
    if (interrupted([&] { return ::fsync(fd); }) < 0) return io_error(operation);
    return {};
}

Result<void> sync_parents(int parent, std::size_t ancestors) {
    if (auto synced = sync_file(parent, "sync output directory"); !synced) return synced;
    if (ancestors == 0) return {};
    const int above = interrupted([&] { return ::openat(parent, "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC); });
    if (above < 0) return io_error("open ancestor directory");
    auto synced = sync_parents(above, ancestors - 1);
    ::close(above);
    return synced;
}

bool same_output(int existing, const OutputReceipt & receipt) {
    struct stat metadata{};
    if (::fstat(existing, &metadata) < 0 || !S_ISREG(metadata.st_mode) ||
        !std::cmp_equal(metadata.st_size, receipt.bytes)) return false;
    Sha256 hash;
    std::array<char, 16384> buffer;
    for (;;) {
        const auto count = interrupted([&] { return ::read(existing, buffer.data(), buffer.size()); });
        if (count < 0) return false;
        if (count == 0) break;
        if (!hash.update({buffer.data(), static_cast<std::size_t>(count)})) return false;
    }
    return hash.finalize().transform(sha256_hex) == receipt.sha256;
}

} // namespace

Diagnostic StorageBudget::exhausted() const {
    return {ErrorCode::allowance_exhausted, pointer_, "output exceeds storage allowance"};
}

Result<void> StorageBudget::reserve(std::uint64_t bytes) {
    if (bytes > remaining_) return std::unexpected(exhausted());
    remaining_ -= bytes;
    return {};
}

void StorageBudget::release(std::uint64_t bytes) noexcept {
    assert(bytes <= limit_ - remaining_);
    remaining_ += bytes;
}

Publication::Publication(std::filesystem::path path, std::string role, StorageBudget & budget)
    : receipt_{std::move(role), std::move(path), {}, 0, false}, budget_(&budget), filename_(receipt_.path.filename().string()) {}

Publication::Publication(Publication && other) noexcept
    : receipt_(std::move(other.receipt_)), budget_(other.budget_), filename_(std::move(other.filename_)),
      staged_(std::exchange(other.staged_, {})), parent_(std::exchange(other.parent_, -1)),
      file_(std::exchange(other.file_, -1)), created_parents_(std::exchange(other.created_parents_, {})),
      parent_depth_(other.parent_depth_), hash_(other.hash_),
      before_footer_(std::move(other.before_footer_)), write_error_(std::move(other.write_error_)),
      prepared_(other.prepared_), visible_(other.visible_), renamed_(std::exchange(other.renamed_, false)) {}

Publication::~Publication() {
    if (!staged_.empty()) {
        const auto removed = interrupted([&] { return ::unlinkat(parent_, staged_.c_str(), 0); });
        if (removed == 0 || errno == ENOENT) budget_->release(receipt_.bytes);
    }
    if (renamed_ && !visible_) {
        struct stat file{}, entry{};
        if (::fstat(file_, &file) == 0 && ::fstatat(parent_, filename_.c_str(), &entry, AT_SYMLINK_NOFOLLOW) == 0 &&
            file.st_dev == entry.st_dev && file.st_ino == entry.st_ino &&
            interrupted([&] { return ::unlinkat(parent_, filename_.c_str(), 0); }) == 0) {
            budget_->release(receipt_.bytes);
            static_cast<void>(sync_file(parent_, "sync output rollback"));
        }
    }
    if (file_ >= 0) ::close(file_);
    if (parent_ >= 0) ::close(parent_);
    if (!visible_) {
        for (auto parent = created_parents_.rbegin(); parent != created_parents_.rend(); ++parent)
            static_cast<void>(interrupted([&] { return ::rmdir(parent->c_str()); }));
    }
}

Result<Publication> Publication::open(std::filesystem::path path, std::string role, StorageBudget & budget) {
    if (budget.remaining() == 0) return std::unexpected(budget.exhausted());
    Publication output(std::move(path), std::move(role), budget);
    if (output.filename_.empty() || output.filename_ == "." || output.filename_ == ".." ||
        output.receipt_.path.native().find('\0') != std::string::npos) return invalid_value("invalid output path");
    auto parent = output.receipt_.path.parent_path();
    if (parent.empty()) parent = ".";
    std::error_code error;
    std::vector<std::filesystem::path> missing;
    for (auto ancestor = parent; !std::filesystem::exists(ancestor, error);) {
        if (error) return io_error("check output directory", error.value());
        auto next = ancestor.parent_path();
        if (next.empty()) next = ".";
        if (next == ancestor) break;
        missing.push_back(ancestor);
        ancestor = std::move(next);
    }
    output.parent_depth_ = missing.size();
    for (auto directory = missing.rbegin(); directory != missing.rend(); ++directory) {
        if (std::filesystem::create_directory(*directory, error)) output.created_parents_.push_back(*directory);
        if (error) return io_error("create output directory", error.value());
    }
    output.parent_ = interrupted([&] { return ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); });
    if (output.parent_ < 0) return io_error("open output directory");

    static std::atomic<unsigned long> sequence{};
    for (;;) {
        auto temporary = ".prologue-" + std::to_string(::getpid()) + "-" +
            std::to_string(sequence.fetch_add(1, std::memory_order_relaxed)) + ".tmp";
        output.file_ = interrupted([&] {
            return ::openat(output.parent_, temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
        });
        if (output.file_ >= 0) {
            output.staged_ = std::move(temporary);
            return output;
        }
        if (errno != EEXIST) return io_error("create staged output");
    }
}

Result<OutputReceipt> Publication::write(std::filesystem::path path, std::string role, StorageBudget & budget,
                                         const StructuredValue & document) {
    auto output = open(std::move(path), std::move(role), budget);
    if (!output) return std::unexpected(std::move(output.error()));
    if (auto added = output->append(document); !added) return std::unexpected(std::move(added.error()));
    return output->finish();
}

Result<void> Publication::append(const StructuredValue & record) {
    const auto encoded = wire_json(record);
    if (!encoded) return std::unexpected(encoded.error());
    return append_encoded_line(*encoded);
}

Result<void> Publication::append_encoded_line(std::string_view json) {
    if (file_ < 0 || visible_ || renamed_ || staged_.empty()) return invalid_value("publication is closed");
    if (write_error_) return std::unexpected(*write_error_);
    auto written = write_line(json);
    if (written) before_footer_.reset();
    return written;
}

Result<void> Publication::write_line(std::string_view json) {
    if (json.size() > max_json_bytes) return std::unexpected(Diagnostic{ErrorCode::limit, "", "JSON record exceeds byte budget"});
    const auto bytes = json.size() + 1;
    if (bytes > Sha256::max_bytes - receipt_.bytes)
        return std::unexpected(Diagnostic{ErrorCode::overflow, "", "output exceeds SHA-256 byte limit"});
    if (auto reserved = budget_->reserve(bytes); !reserved) return reserved;
    prepared_ = false;
    receipt_.bytes += bytes;
    auto written = write_all(file_, json).and_then([&] { return write_all(file_, "\n"); });
    if (written) written = hash_.update(json).and_then([&] { return hash_.update("\n"); });
    if (!written) write_error_ = written.error();
    return written;
}

Result<void> Publication::prepare() {
    if (file_ < 0 || visible_ || renamed_ || staged_.empty()) return invalid_value("publication is closed");
    if (write_error_) return std::unexpected(*write_error_);
    if (!prepared_) {
        auto hash = hash_;
        auto digest = hash.finalize().transform(sha256_hex);
        if (!digest) return std::unexpected(digest.error());
        if (auto synced = sync_file(file_, "sync staged output"); !synced) return synced;
        receipt_.sha256 = *std::move(digest);
        prepared_ = true;
    }
    return {};
}

Result<void> Publication::seal(const StructuredValue & footer) {
    if (file_ < 0 || visible_ || renamed_ || staged_.empty()) return invalid_value("publication is closed");
    if (write_error_) return std::unexpected(*write_error_);
    const auto encoded = wire_json(footer);
    if (!encoded) return std::unexpected(encoded.error());
    const bool replacing = before_footer_.has_value();
    if (replacing) {
        const auto & [size, hash] = *before_footer_;
        prepared_ = false;
        if (interrupted([&] { return ::ftruncate(file_, static_cast<off_t>(size)); }) < 0 ||
            interrupted([&] { return ::lseek(file_, static_cast<off_t>(size), SEEK_SET); }) < 0) {
            write_error_ = io_error("replace staged footer").error();
            return std::unexpected(*write_error_);
        }
        budget_->release(receipt_.bytes - size);
        receipt_.bytes = size;
        hash_ = hash;
    } else {
        before_footer_.emplace(receipt_.bytes, hash_);
    }
    if (auto written = write_line(*encoded); !written) {
        if (replacing) write_error_ = written.error();
        return written;
    }
    return prepare();
}

Result<OutputReceipt> Publication::finish(bool complete, bool transactional) {
    if (file_ < 0) return invalid_value("publication is closed");
    if (write_error_) return std::unexpected(*write_error_);
    if (!visible_ && !staged_.empty()) {
        if (!prepared_) {
            if (transactional) return invalid_value("publication must be prepared before committing");
            if (auto synced = prepare(); !synced) return std::unexpected(synced.error());
        }
        receipt_.complete = complete;
        if (interrupted([&] { return ::renameat2(parent_, staged_.c_str(), parent_, filename_.c_str(), RENAME_NOREPLACE); }) == 0) {
            renamed_ = true;
            staged_.clear();
        } else {
            if (errno != EEXIST) return io_error("publish staged output");
            const int existing = interrupted([&] {
                return ::openat(parent_, filename_.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
            });
            if (existing < 0)
                return std::unexpected(Diagnostic{ErrorCode::conflict, "", "publication path conflict at " + receipt_.path.string()});
            const bool same = same_output(existing, receipt_);
            ::close(existing);
            if (!same)
                return std::unexpected(Diagnostic{ErrorCode::conflict, "", "publication content conflict at " + receipt_.path.string()});
            if (interrupted([&] { return ::unlinkat(parent_, staged_.c_str(), 0); }) < 0) return io_error("remove duplicate staging file");
            staged_.clear();
            budget_->release(receipt_.bytes);
        }
    }
    if (complete != receipt_.complete) return invalid_value("publication completeness already committed");
    if (auto synced = sync_parents(parent_, parent_depth_); !synced) return std::unexpected(std::move(synced.error()));
    if (!transactional) commit();
    return receipt_;
}

} // namespace prologue
