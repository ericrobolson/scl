#include "test_runner.h"
#include "reader.h"
#include "macro.h"
#include "codegen.h"
#include "vm.h"
#include "project.h"
#include "core/types.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <dirent.h>
#include <sys/stat.h>

namespace scl {

// ---------------------------------------------------------------------------
// File discovery
// ---------------------------------------------------------------------------

/// Check if a filename ends with _test.scl.
static bool is_test_file(const char* name) {
    size_t len = std::strlen(name);
    static constexpr const char* SUFFIX = "_test.scl";
    static constexpr size_t SUFFIX_LEN = 9; // strlen("_test.scl")
    if (len < SUFFIX_LEN) return false;
    return std::strcmp(name + len - SUFFIX_LEN, SUFFIX) == 0;
}

/// Recursively walk a directory, collecting paths to *_test.scl files.
static void find_test_files(const std::string& dir,
                            std::vector<std::string>& out) {
    DIR* d = opendir(dir.c_str());
    if (!d) return;

    struct dirent* entry = nullptr;
    while ((entry = readdir(d)) != nullptr) {
        // Skip . and ..
        if (entry->d_name[0] == '.') continue;

        std::string path = dir + "/" + entry->d_name;

        struct stat st;
        if (stat(path.c_str(), &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            find_test_files(path, out);
        } else if (S_ISREG(st.st_mode) && is_test_file(entry->d_name)) {
            out.push_back(path);
        }
    }

    closedir(d);
}

// ---------------------------------------------------------------------------
// Result display
// ---------------------------------------------------------------------------

static constexpr int DOT_FILL_WIDTH = 40;

/// Print a single test result line with dot-fill alignment.
static void print_test_result(const TestResult& r) {
    int name_len = static_cast<int>(r.test_name.size());
    int dots = DOT_FILL_WIDTH - name_len;
    if (dots < 2) dots = 2;

    std::printf("  %s ", r.test_name.c_str());
    for (int i = 0; i < dots; i++) std::putchar('.');
    std::printf(" %s\n", r.status == TestStatus::Pass ? "PASS" : "FAIL");

    if (r.status == TestStatus::Fail && !r.failure_message.empty()) {
        std::printf("    %s\n", r.failure_message.c_str());
    }
}

/// Print the final summary line.
static void print_summary(const TestSuiteResult& suite) {
    std::printf("\n%d tests, %d assertions, %d failures\n",
                suite.total, suite.assertion_count, suite.failed);
}

// ---------------------------------------------------------------------------
// Single file execution
// ---------------------------------------------------------------------------

/// Run all tests in a single .scl file. Appends results to suite.
static void run_test_file(const std::string& path, TestSuiteResult& suite) {
    std::string source = read_file(path.c_str());
    if (source.empty()) {
        std::fprintf(stderr, "warning: cannot read test file '%s'\n",
                     path.c_str());
        return;
    }

    // Parse.
    auto parsed = read_all(source, path);
    if (!parsed.error.empty()) {
        TestResult r;
        r.test_name = path;
        r.status = TestStatus::Error;
        r.failure_message = parsed.error;
        suite.results.push_back(r);
        suite.total++;
        suite.failed++;
        return;
    }

    // Expand macros.
    ExpanderState expander;
    auto expanded = expand_all(parsed.forms, expander);

    // Codegen.
    auto chunk = generate(expanded, path);

    // Execute in VM.
    VM vm;
    vm.init();
    auto err = vm.execute(chunk);

    if (!err.empty()) {
        TestResult r;
        r.test_name = path;
        r.status = TestStatus::Fail;
        r.assertion_count = 1;
        r.failure_message = err;
        suite.results.push_back(r);
        suite.total++;
        suite.failed++;
        suite.assertion_count++;
    } else {
        // Treat the whole file as one passing test for v1.
        TestResult r;
        r.test_name = path;
        r.status = TestStatus::Pass;
        r.assertion_count = 1;
        suite.results.push_back(r);
        suite.total++;
        suite.passed++;
        suite.assertion_count++;
    }

    vm.destroy();
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

int run_tests(const char* project_dir) {
    std::string toml_path = std::string(project_dir) + "/scl.toml";
    auto cfg = parse_scl_toml(toml_path);

    if (cfg.test_dir.empty()) {
        cfg.test_dir = "tests";
    }

    std::string test_root = std::string(project_dir) + "/" + cfg.test_dir;

    // Discover test files.
    std::vector<std::string> test_files;
    find_test_files(test_root, test_files);

    if (test_files.empty()) {
        std::printf("No test files found in '%s'\n", test_root.c_str());
        return 0;
    }

    std::printf("Running tests in %s\n\n", test_root.c_str());

    // Run each test file.
    TestSuiteResult suite;
    for (const auto& file : test_files) {
        // Print namespace header (derive from file path).
        std::printf("%s\n", file.c_str());
        run_test_file(file, suite);

        // Print results for this file.
        for (size_t i = suite.results.size() - 1; i < suite.results.size(); i--) {
            if (suite.results[i].test_name == file) {
                print_test_result(suite.results[i]);
                break;
            }
        }
    }

    print_summary(suite);

    return suite.failed > 0 ? 1 : 0;
}

} // namespace scl
