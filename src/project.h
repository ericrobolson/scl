#pragma once

#include "core/types.h"
#include <string>

namespace scl {

/// Scaffold a new SCL project with directory tree and template files.
/// Creates: src/<name>/, tests/<name>/, core.scl, core_test.scl,
///          .scl_init, scl.toml.
/// @param name  project name (used as directory name and namespace)
/// @return 0 on success, 1 on failure
int scaffold_project(const char* name);

/// Parse an scl.toml configuration file into a ProjectConfig.
/// Handles [project] (name, version, entry) and [test] (dir) sections.
/// @param path  path to scl.toml
/// @return populated ProjectConfig, or empty fields on parse failure
ProjectConfig parse_scl_toml(const std::string& path);

/// Read an entire file into a string. Returns empty string on failure.
std::string read_file(const char* path);

/// Write content to a file, creating parent directories as needed.
void write_file(const std::string& path, const std::string& content);

} // namespace scl
