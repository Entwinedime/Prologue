#pragma once

#include <string_view>
#include <utility>

#include "core/contracts/json.hpp"

namespace prologue {

// Context references appear only inside explicitly named work snapshots.
class ContextValues {
public:
    template<class Index>
    static void encode(StructuredValue & frame, const Index & index) {
        walk(frame, [&](StructuredValue & field) { field = index(std::as_const(field)); });
    }

    template<class Visit>
    static void visit(const StructuredValue & frame, const Visit & visitor) {
        walk(frame, visitor);
    }

    static bool matches(const StructuredValue & encoded, const StructuredValue & actual,
                        const StructuredValue::Array & values) {
        if (!actual.is_object()) return encoded == actual;
        if (!encoded.is_object() || encoded.size() != actual.size()) return false;
        for (const auto & [name, field] : actual.members()) {
            const auto * recorded = encoded.find(name);
            if (!recorded) return false;
            if (snapshot(name) && field.is_object()) {
                if (!matches_snapshot(*recorded, field, values)) return false;
            } else if (name == "callers" && field.is_array()) {
                if (!recorded->is_array() || recorded->size() != field.size()) return false;
                for (std::size_t index = 0; index < field.size(); ++index)
                    if (!matches(recorded->elements()[index], field.elements()[index], values)) return false;
            } else if (nested(name)) {
                if (!matches(*recorded, field, values)) return false;
            } else if (*recorded != field) {
                return false;
            }
        }
        return true;
    }

private:
    template<class Frame, class Visit>
    static void walk(Frame & frame, const Visit & visitor) {
        if (!frame.is_object()) return;
        for (auto & [name, value] : frame.members()) {
            if (snapshot(name) && value.is_object()) {
                for (auto & [_, field] : value.members()) visitor(field);
            } else if (name == "callers" && value.is_array()) {
                for (auto & caller : value.elements()) walk(caller, visitor);
            } else if (nested(name)) {
                walk(value, visitor);
            }
        }
    }

    static bool snapshot(std::string_view name) {
        return name == "context" || name == "entry_context" || name == "exit_context" || name == "observation_context";
    }

    static bool nested(std::string_view name) { return name == "work" || name == "continuation"; }

    static bool matches_snapshot(const StructuredValue & encoded, const StructuredValue & actual,
                                 const StructuredValue::Array & values) {
        if (!encoded.is_object() || encoded.size() != actual.size()) return false;
        for (const auto & [name, field] : actual.members()) {
            const auto * reference = encoded.find(name);
            if (!reference || !reference->is_object() || reference->size() != 1) return false;
            const auto index = JsonCursor(*reference).read<std::size_t>("context_ref");
            if (!index || *index >= values.size() || values[*index] != field) return false;
        }
        return true;
    }
};

} // namespace prologue
