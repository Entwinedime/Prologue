#pragma once

#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/contracts/json.hpp"

namespace prologue {

class WireIds {
public:
    explicit WireIds(const StructuredValue::Array & values) {
        std::map<std::int64_t, const StructuredValue *> sorted;
        for (const auto & row : values) {
            const auto id = row.at("id").get<std::int64_t>();
            if (id < 0 || !sorted.emplace(id, &row).second)
                throw std::invalid_argument("negative or repeated graph declaration ID");
        }
        for (const auto & [id, row] : sorted) {
            indices_.emplace(id, rows_.size());
            rows_.push_back(row);
        }
    }

    const std::vector<const StructuredValue *> & rows() const noexcept { return rows_; }

    std::size_t at(std::int64_t id) const {
        const auto index = indices_.find(id);
        if (index == indices_.end()) throw std::invalid_argument("undefined graph reference " + std::to_string(id));
        return index->second;
    }

    std::size_t at(const StructuredValue & id) const { return at(id.get<std::int64_t>()); }

    void order_scopes() {
        std::vector<std::vector<std::size_t>> successors(rows_.size());
        std::set<std::size_t> ready;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const auto parent = rows_[i]->at("parent");
            if (parent.is_null()) ready.insert(i);
            else successors[at(parent)].push_back(i);
        }
        if (ready.size() != 1)
            throw std::invalid_argument("scope references require one root");
        std::vector<const StructuredValue *> ordered;
        ordered.reserve(rows_.size());
        while (!ready.empty()) {
            const auto position = *ready.begin();
            ready.erase(ready.begin());
            const auto row = rows_[position];
            ready.insert(successors[position].begin(), successors[position].end());
            indices_.at(row->at("id").get<std::int64_t>()) = ordered.size();
            ordered.push_back(row);
        }
        if (ordered.size() != rows_.size()) throw std::invalid_argument("scope references contain a cycle");
        rows_ = std::move(ordered);
    }

private:
    std::map<std::int64_t, std::size_t> indices_;
    std::vector<const StructuredValue *> rows_;
};

} // namespace prologue
