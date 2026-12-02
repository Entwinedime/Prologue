#pragma once

#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/contracts/json.hpp"

namespace prologue {

class WireIds {
public:
    [[nodiscard]] static Result<WireIds> read(const JsonCursor & cursor) {
        auto values = cursor.as<StructuredValue::Array>();
        if (!values) return std::unexpected(std::move(values.error()));
        std::map<std::int64_t, const StructuredValue *> sorted;
        for (std::size_t index = 0; index < (**values).size(); ++index) {
            const auto row = cursor.element(index);
            const auto id = row->read<std::int64_t>("id");
            if (!id) return std::unexpected(id.error());
            if (*id < 0 || !sorted.emplace(*id, &row->value()).second)
                return invalid_value("negative or repeated graph declaration ID", append_json_pointer(row->pointer(), "id"));
        }
        WireIds result(**values, cursor.pointer());
        for (const auto & [id, row] : sorted) {
            result.indices_.emplace(id, result.rows_.size());
            result.rows_.push_back(row);
            result.ids_.push_back(id);
        }
        return result;
    }

    const std::vector<const StructuredValue *> & rows() const & noexcept { return rows_; }
    const std::vector<const StructuredValue *> & rows() const && = delete;

    [[nodiscard]] Result<std::size_t> resolve(std::int64_t id, std::string pointer = {}) const {
        const auto index = indices_.find(id);
        if (index == indices_.end()) return std::unexpected(Diagnostic{
            ErrorCode::invalid_reference, std::move(pointer), "undefined graph reference " + std::to_string(id)});
        return index->second;
    }

    [[nodiscard]] Result<std::size_t> resolve(const JsonCursor & owner, std::string_view name) const {
        const auto id = owner.read<std::int64_t>(name);
        if (!id) return std::unexpected(id.error());
        return resolve(*id, append_json_pointer(owner.pointer(), name));
    }

    [[nodiscard]] Result<void> order_scopes() {
        std::vector<std::vector<std::size_t>> successors(rows_.size());
        std::set<std::size_t> ready;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const auto cursor = row(*rows_[i]);
            const auto parent = cursor.field("parent");
            if (!parent) return std::unexpected(parent.error());
            if (parent->value().is_null()) ready.insert(i);
            else {
                const auto owner = resolve(cursor, "parent");
                if (!owner) return std::unexpected(owner.error());
                successors[*owner].push_back(i);
            }
        }
        if (ready.size() != 1)
            return invalid_value("scope references require one root", "/scopes");
        std::vector<const StructuredValue *> ordered;
        ordered.reserve(rows_.size());
        std::vector<std::int64_t> ids;
        ids.reserve(rows_.size());
        while (!ready.empty()) {
            const auto position = *ready.begin();
            ready.erase(ready.begin());
            const auto row = rows_[position];
            ready.insert(successors[position].begin(), successors[position].end());
            ids.push_back(ids_[position]);
            ordered.push_back(row);
        }
        if (ordered.size() != rows_.size())
            return std::unexpected(Diagnostic{ErrorCode::cycle, "/scopes", "scope references contain a cycle"});
        for (std::size_t index = 0; index < ids.size(); ++index) indices_.find(ids[index])->second = index;
        ids_ = std::move(ids);
        rows_ = std::move(ordered);
        return {};
    }

    [[nodiscard]] JsonCursor row(const StructuredValue & value) const {
        const auto ordinal = std::distance(source_.data(), &value);
        return JsonCursor(value, append_json_pointer(pointer_, std::to_string(ordinal)));
    }

private:
    WireIds(const StructuredValue::Array & source, std::string pointer)
        : source_(source), pointer_(std::move(pointer)) {}

    const StructuredValue::Array & source_;
    std::string pointer_;
    std::map<std::int64_t, std::size_t> indices_;
    std::vector<const StructuredValue *> rows_;
    std::vector<std::int64_t> ids_;
};

} // namespace prologue
