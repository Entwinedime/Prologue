#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/json.hpp"
#include "core/contracts/sha256.hpp"

namespace prologue {

class StorageBudget {
public:
    explicit StorageBudget(std::uint64_t limit, std::string_view pointer = "/limits/storage_bytes")
        : limit_(limit), remaining_(limit), pointer_(pointer) {}
    Diagnostic exhausted() const;
    StorageBudget(const StorageBudget &) = delete;
    StorageBudget & operator=(const StorageBudget &) = delete;

    [[nodiscard]] Result<void> reserve(std::uint64_t bytes);
    void release(std::uint64_t bytes) noexcept;
    std::uint64_t remaining() const noexcept { return remaining_; }

private:
    std::uint64_t limit_;
    std::uint64_t remaining_;
    std::string pointer_;
};

struct OutputReceipt {
    std::string role;
    std::filesystem::path path;
    std::string sha256;
    std::uint64_t bytes;
    bool complete;
};

// The budget must outlive its writer. A staged file is removed on abandonment.
class Publication {
public:
    [[nodiscard]] static Result<Publication> open(std::filesystem::path path, std::string role, StorageBudget & budget);
    [[nodiscard]] static Result<OutputReceipt> write(std::filesystem::path path, std::string role, StorageBudget & budget,
                                                    const StructuredValue & document);
    ~Publication();
    Publication(Publication && other) noexcept;
    Publication & operator=(Publication &&) = delete;

    [[nodiscard]] Result<void> append(const StructuredValue & record);
    // For the graph encoder, which already emits a compact JSON document row by row.
    [[nodiscard]] Result<void> append_encoded_line(std::string_view json);
    [[nodiscard]] Result<void> prepare();
    [[nodiscard]] Result<void> seal(const StructuredValue & footer);
    [[nodiscard]] Result<OutputReceipt> finish(bool complete = true, bool transactional = false);
    void commit() noexcept { visible_ = true; }

private:
    Publication(std::filesystem::path path, std::string role, StorageBudget & budget);

    [[nodiscard]] Result<void> write_line(std::string_view json);

    OutputReceipt receipt_;
    StorageBudget * budget_;
    std::string filename_;
    std::string staged_;
    int parent_ = -1;
    int file_ = -1;
    std::vector<std::filesystem::path> created_parents_;
    std::size_t parent_depth_ = 0;
    Sha256 hash_;
    std::optional<std::pair<std::uint64_t, Sha256>> before_footer_;
    std::optional<Diagnostic> write_error_;
    bool prepared_ = false;
    bool visible_ = false;
    bool renamed_ = false;
};

} // namespace prologue
