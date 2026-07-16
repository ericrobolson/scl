#pragma once

#include "core/types.h"
#include <string>
#include <vector>

namespace scl {

/// Result of parsing SCL source into S-expression trees.
struct ReadResult {
    std::vector<SExpr> forms;
    std::string error;
};

/// Parse all top-level forms from source text.
/// @param source     SCL source code
/// @param file_path  file name for error messages and SourceLoc
/// @return ReadResult with parsed forms, or .error set on failure
ReadResult read_all(const std::string& source, const std::string& file_path);

} // namespace scl
