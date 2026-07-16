#pragma once

#include "scl_platform.h"

#ifdef SCL_CAP_TERMINAL

namespace scl {

/// Start the interactive REPL (read-eval-print loop).
/// Reads from stdin, supports multiline input via paren balancing,
/// and dispatches REPL commands (:q, :h, :reset).
void repl_start();

} // namespace scl

#endif // SCL_CAP_TERMINAL
