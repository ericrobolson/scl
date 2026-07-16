#include "project.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <sys/stat.h>

namespace scl {

// ---------------------------------------------------------------------------
// Directory helpers
// ---------------------------------------------------------------------------

/// Create a single directory. Returns true on success or if it already exists.
static bool make_dir(const std::string& path) {
    int rc = mkdir(path.c_str(), 0755);
    return rc == 0 || errno == EEXIST;
}

/// Recursively create directories for the given path (mkdir -p equivalent).
static bool ensure_parent_dirs(const std::string& path) {
    size_t pos = 0;
    while ((pos = path.find('/', pos + 1)) != std::string::npos) {
        std::string segment = path.substr(0, pos);
        if (!make_dir(segment)) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// File I/O utilities
// ---------------------------------------------------------------------------

std::string read_file(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return {};
    std::fseek(f, 0, SEEK_END);
    long len = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::string buf;
    buf.resize(static_cast<size_t>(len));
    std::fread(&buf[0], 1, static_cast<size_t>(len), f);
    std::fclose(f);
    return buf;
}

void write_file(const std::string& path, const std::string& content) {
    ensure_parent_dirs(path);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fwrite(content.data(), 1, content.size(), f);
    std::fclose(f);
}

// ---------------------------------------------------------------------------
// TOML parsing helpers
// ---------------------------------------------------------------------------

/// Strip leading and trailing whitespace from a string.
static std::string trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

/// Remove surrounding double quotes from a TOML value string.
static std::string unquote(const std::string& s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

// ---------------------------------------------------------------------------
// parse_scl_toml
// ---------------------------------------------------------------------------

ProjectConfig parse_scl_toml(const std::string& path) {
    ProjectConfig cfg;
    std::string content = read_file(path.c_str());
    if (content.empty()) return cfg;

    enum class Section { None, Project, Test };
    Section current = Section::None;

    size_t pos = 0;
    while (pos < content.size()) {
        // Extract one line.
        size_t eol = content.find('\n', pos);
        if (eol == std::string::npos) eol = content.size();
        std::string line = trim(content.substr(pos, eol - pos));
        pos = eol + 1;

        // Skip empty lines and comments.
        if (line.empty() || line[0] == '#') continue;

        // Section headers.
        if (line == "[project]") { current = Section::Project; continue; }
        if (line == "[test]")    { current = Section::Test;    continue; }
        if (line[0] == '[')      { current = Section::None;    continue; }

        // Key = value pairs.
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = trim(line.substr(0, eq));
        std::string val = unquote(trim(line.substr(eq + 1)));

        if (current == Section::Project) {
            if (key == "name")    cfg.name       = val;
            if (key == "version") cfg.version    = val;
            if (key == "entry")   cfg.entry_path = val;
        } else if (current == Section::Test) {
            if (key == "dir") cfg.test_dir = val;
        }
    }

    return cfg;
}

// ---------------------------------------------------------------------------
// scaffold_project
// ---------------------------------------------------------------------------

static constexpr const char* TOML_TEMPLATE =
    "[project]\n"
    "name = \"%s\"\n"
    "version = \"0.1.0\"\n"
    "entry = \"src/%s/core.scl\"\n"
    "\n"
    "[test]\n"
    "dir = \"tests/%s\"\n";

static constexpr const char* CORE_SCL_TEMPLATE =
    "(ns %s.core\n"
    "  (:require [scl.io :as io]))\n"
    "\n"
    "(defn main [args]\n"
    "  (io/println \"hello world\"))\n";

static constexpr const char* CORE_TEST_SCL_TEMPLATE =
    "(ns %s.core-test\n"
    "  (:require [%s.core :as core]))\n"
    "\n"
    "(deftest placeholder\n"
    "  (assert= 1 1))\n";

int scaffold_project(const char* name) {
    if (!name || std::strlen(name) == 0) {
        std::fprintf(stderr, "scl new: project name must not be empty\n");
        return 1;
    }

    // Check if directory already exists.
    struct stat st;
    if (stat(name, &st) == 0) {
        std::fprintf(stderr, "scl new: directory '%s' already exists\n", name);
        return 1;
    }

    std::string base(name);

    // Create directory tree.
    make_dir(base);
    make_dir(base + "/src");
    make_dir(base + "/src/" + name);
    make_dir(base + "/tests");
    make_dir(base + "/tests/" + name);

    // Write scl.toml.
    char buf[1024];
    std::snprintf(buf, sizeof(buf), TOML_TEMPLATE, name, name, name);
    write_file(base + "/scl.toml", buf);

    // Write src/<name>/core.scl.
    std::snprintf(buf, sizeof(buf), CORE_SCL_TEMPLATE, name);
    write_file(base + "/src/" + name + "/core.scl", buf);

    // Write tests/<name>/core_test.scl.
    std::snprintf(buf, sizeof(buf), CORE_TEST_SCL_TEMPLATE, name, name);
    write_file(base + "/tests/" + name + "/core_test.scl", buf);

    // Write .scl_init (empty sentinel).
    write_file(base + "/.scl_init", "");

    std::printf("Created project '%s'\n", name);
    return 0;
}

} // namespace scl
