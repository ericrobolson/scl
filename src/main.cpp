#include "scl_platform.h"
#include "core/types.h"
#include "reader.h"
#include "macro.h"
#include "codegen.h"
#include "vm.h"
#include "test_runner.h"
#include "project.h"

#ifdef SCL_CAP_TERMINAL
#include "repl.h"
#endif

#include <cstdio>
#include <cstring>

static void print_usage() {
    std::printf("Usage: scl <command> [args]\n\n");
    std::printf("Commands:\n");
    std::printf("  new <name>          Scaffold a new project\n");
    std::printf("  run <file.scl>      Compile and execute\n");
    std::printf("  build <file.scl>    Compile to .lua\n");
    std::printf("  repl                Interactive REPL\n");
    std::printf("  test                Run project tests\n");
}

static int cmd_run(int argc, const char** argv) {
    if (argc < 1) {
        std::fprintf(stderr, "scl run: missing file argument\n");
        return 1;
    }
    const char* file_path = argv[0];

    std::vector<std::string> args;
    bool past_separator = false;
    for (int i = 1; i < argc; i++) {
        if (!past_separator && std::strcmp(argv[i], "--") == 0) {
            past_separator = true;
            continue;
        }
        if (past_separator) {
            args.push_back(argv[i]);
        }
    }

    auto source = scl::read_file(file_path);
    if (source.empty()) {
        std::fprintf(stderr, "scl run: cannot read '%s'\n", file_path);
        return 1;
    }

    auto sexpr_result = scl::read_all(source, file_path);
    if (!sexpr_result.error.empty()) {
        std::fprintf(stderr, "%s\n", sexpr_result.error.c_str());
        return 1;
    }

    scl::ExpanderState expander;
    auto expanded = scl::expand_all(sexpr_result.forms, expander);

    auto chunk = scl::generate(expanded, file_path);

    scl::VM vm;
    vm.init();
    auto err = vm.execute_main(chunk, args);
    if (!err.empty()) {
        std::fprintf(stderr, "%s\n", err.c_str());
        vm.destroy();
        return 1;
    }

    vm.destroy();
    return 0;
}

static int cmd_build(int argc, const char** argv) {
    if (argc < 1) {
        std::fprintf(stderr, "scl build: missing file argument\n");
        return 1;
    }
    const char* file_path = argv[0];

    auto source = scl::read_file(file_path);
    if (source.empty()) {
        std::fprintf(stderr, "scl build: cannot read '%s'\n", file_path);
        return 1;
    }

    auto sexpr_result = scl::read_all(source, file_path);
    if (!sexpr_result.error.empty()) {
        std::fprintf(stderr, "%s\n", sexpr_result.error.c_str());
        return 1;
    }

    scl::ExpanderState expander;
    auto expanded = scl::expand_all(sexpr_result.forms, expander);
    auto chunk = scl::generate(expanded, file_path);

    std::string out_path = std::string("build/") + file_path;
    auto dot = out_path.rfind('.');
    if (dot != std::string::npos) {
        out_path = out_path.substr(0, dot) + ".lua";
    }

    scl::write_file(out_path, chunk.lua_source);
    std::printf("Compiled to %s\n", out_path.c_str());
    return 0;
}

int main(int argc, const char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    const char* cmd = argv[1];
    int sub_argc = argc - 2;
    const char** sub_argv = argv + 2;

    if (std::strcmp(cmd, "new") == 0) {
        if (sub_argc < 1) {
            std::fprintf(stderr, "scl new: missing project name\n");
            return 1;
        }
        return scl::scaffold_project(sub_argv[0]);
    }

    if (std::strcmp(cmd, "run") == 0) {
        return cmd_run(sub_argc, sub_argv);
    }

    if (std::strcmp(cmd, "build") == 0) {
        return cmd_build(sub_argc, sub_argv);
    }

    if (std::strcmp(cmd, "repl") == 0) {
#ifdef SCL_CAP_TERMINAL
        scl::repl_start();
        return 0;
#else
        std::fprintf(stderr, "scl repl: not available on this platform (requires terminal capability)\n");
        return 1;
#endif
    }

    if (std::strcmp(cmd, "test") == 0) {
        return scl::run_tests(".");
    }

    std::fprintf(stderr, "scl: unknown command '%s'\n", cmd);
    print_usage();
    return 1;
}
