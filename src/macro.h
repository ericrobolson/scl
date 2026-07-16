#pragma once

#include "core/types.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace scl {

/// Maximum macro expansion depth before aborting (prevents infinite recursion).
static constexpr int MAX_EXPANSION_DEPTH = 256;

/// Persistent state for the macro expander across an entire compilation unit.
struct ExpanderState {
    std::unordered_map<std::string, MacroDef> macros;
    int gensym_counter = 0;
    std::unordered_map<std::string, std::string> docstrings;
};

/// Expand all macro calls in a sequence of top-level forms.
/// Registers defmacro definitions into state and removes them from output.
/// Extracts docstrings from defn forms into state.docstrings.
/// @param forms  parsed S-expressions from the reader
/// @param state  macro expander state (accumulated across calls)
/// @return expanded forms with macros applied
std::vector<SExpr> expand_all(const std::vector<SExpr>& forms, ExpanderState& state);

} // namespace scl
