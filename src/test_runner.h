#pragma once

namespace scl {

/// Discover and run all *_test.scl files in the project test directory.
/// Parses scl.toml to find the test dir, walks it recursively, and
/// for each test file: read -> parse -> expand -> codegen -> execute in VM.
/// @param project_dir  root directory of the SCL project (typically ".")
/// @return 0 if all tests pass, 1 if any fail
int run_tests(const char* project_dir);

} // namespace scl
