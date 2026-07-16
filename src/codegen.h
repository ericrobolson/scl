#pragma once

#include "core/types.h"
#include <string>
#include <vector>

namespace scl {

/// Generate Lua 5.4 source from expanded S-expression forms.
/// Emits source map comments on every meaningful line for debugging.
/// @param forms      expanded top-level forms from the macro expander
/// @param file_path  source file path (used in source map comments)
/// @return LuaChunk with Lua source and source mappings
LuaChunk generate(const std::vector<SExpr>& forms, const std::string& file_path);

} // namespace scl
