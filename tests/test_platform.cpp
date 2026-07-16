#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS
#include <doctest.h>
#include "scl_platform.h"
#include "core/types.h"
#include "vm.h"

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Build a LuaChunk from raw Lua source with no source mappings.
static scl::LuaChunk make_chunk(const char* lua_source) {
    return scl::LuaChunk{lua_source, {}};
}

// ---------------------------------------------------------------------------
// Compile-time capability defines
// ---------------------------------------------------------------------------

TEST_CASE("platform: desktop build has all capability defines") {
#if !defined(__wasm__) && !defined(__ANDROID__) \
    && !(defined(__APPLE__) && (TARGET_OS_IOS || TARGET_OS_TV))

#ifdef SCL_CAP_TERMINAL
    CHECK(true);
#else
    FAIL("SCL_CAP_TERMINAL should be defined on desktop");
#endif

#ifdef SCL_CAP_FILESYSTEM
    CHECK(true);
#else
    FAIL("SCL_CAP_FILESYSTEM should be defined on desktop");
#endif

#ifdef SCL_CAP_PROCESS
    CHECK(true);
#else
    FAIL("SCL_CAP_PROCESS should be defined on desktop");
#endif

#ifdef SCL_CAP_NETWORK
    CHECK(true);
#else
    FAIL("SCL_CAP_NETWORK should be defined on desktop");
#endif

#ifdef SCL_CAP_HOTRELOAD
    CHECK(true);
#else
    FAIL("SCL_CAP_HOTRELOAD should be defined on desktop");
#endif

#endif // desktop guard
}

TEST_CASE("platform: HOTRELOAD implies FILESYSTEM") {
    // Hot-reload requires reading files from disk, so HOTRELOAD
    // must never be defined without FILESYSTEM.
#ifdef SCL_CAP_HOTRELOAD
#ifndef SCL_CAP_FILESYSTEM
    FAIL("SCL_CAP_HOTRELOAD requires SCL_CAP_FILESYSTEM");
#else
    CHECK(true);
#endif
#else
    // HOTRELOAD not defined — nothing to check, just pass
    CHECK(true);
#endif
}

TEST_CASE("platform: no WASM defines on desktop build") {
#ifndef __wasm__
    CHECK(true);
#else
    FAIL("__wasm__ should not be defined on a desktop build");
#endif
}

TEST_CASE("platform: TERMINAL and WASM are mutually exclusive") {
#ifdef SCL_CAP_TERMINAL
#ifdef __wasm__
    FAIL("SCL_CAP_TERMINAL should not be defined on WASM");
#else
    CHECK(true);
#endif
#else
    CHECK(true);
#endif
}

TEST_CASE("platform: HOTRELOAD and WASM are mutually exclusive") {
#ifdef SCL_CAP_HOTRELOAD
#ifdef __wasm__
    FAIL("SCL_CAP_HOTRELOAD should not be defined on WASM");
#else
    CHECK(true);
#endif
#else
    CHECK(true);
#endif
}

TEST_CASE("platform: PROCESS and WASM are mutually exclusive") {
#ifdef SCL_CAP_PROCESS
#ifdef __wasm__
    FAIL("SCL_CAP_PROCESS should not be defined on WASM");
#else
    CHECK(true);
#endif
#else
    CHECK(true);
#endif
}

// ---------------------------------------------------------------------------
// VM capability detection
// ---------------------------------------------------------------------------

TEST_CASE("platform: VM init creates valid state") {
    scl::VM vm;
    vm.init();
    CHECK(vm.state() != nullptr);
    vm.destroy();
}

TEST_CASE("platform: VM init populates capabilities correctly") {
    scl::VM vm;
    vm.init();
    // On desktop, capable? should return true for all capabilities.
    std::string err;

    err = vm.execute(make_chunk(
        "assert(capable_QMARK_(':terminal') == true, "
        "'terminal should be available on desktop')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(capable_QMARK_(':filesystem') == true, "
        "'filesystem should be available on desktop')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(capable_QMARK_(':process') == true, "
        "'process should be available on desktop')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(capable_QMARK_(':network') == true, "
        "'network should be available on desktop')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(capable_QMARK_(':hotreload') == true, "
        "'hotreload should be available on desktop')"));
    CHECK(err.empty());

    vm.destroy();
}

// ---------------------------------------------------------------------------
// capable? function behavior
// ---------------------------------------------------------------------------

TEST_CASE("platform: capable? returns boolean type") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local r = capable_QMARK_(':filesystem')\n"
        "assert(type(r) == 'boolean', 'capable? should return boolean')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: capable? returns true for each desktop capability") {
    scl::VM vm;
    vm.init();
    std::string err;

    const char* keywords[] = {
        ":terminal", ":filesystem", ":process", ":network", ":hotreload"
    };
    for (const char* kw : keywords) {
        char lua[256];
        std::snprintf(lua, sizeof(lua),
            "assert(capable_QMARK_('%s') == true, "
            "'%s should be available on desktop')", kw, kw);
        err = vm.execute(make_chunk(lua));
        CHECK(err.empty());
    }

    vm.destroy();
}

TEST_CASE("platform: capable? returns false for unknown keywords") {
    scl::VM vm;
    vm.init();
    std::string err;

    const char* bad_keywords[] = {
        ":teleportation", ":gpu", ":bluetooth", ":quantum", ""
    };
    for (const char* kw : bad_keywords) {
        char lua[256];
        std::snprintf(lua, sizeof(lua),
            "assert(capable_QMARK_('%s') == false, "
            "'%s should not be a valid capability')", kw, kw);
        err = vm.execute(make_chunk(lua));
        CHECK(err.empty());
    }

    vm.destroy();
}

TEST_CASE("platform: capable? coerces number to string and returns false") {
    scl::VM vm;
    vm.init();
    // Lua coerces numbers to strings via luaL_checkstring, so this
    // becomes capable_QMARK_("42") which is not a valid capability keyword.
    std::string err = vm.execute(make_chunk(
        "assert(capable_QMARK_(42) == false)"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: capable? errors on nil input") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk("capable_QMARK_(nil)"));
    CHECK_FALSE(err.empty());
    vm.destroy();
}

TEST_CASE("platform: capable? errors on boolean input") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk("capable_QMARK_(true)"));
    CHECK_FALSE(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Capability keyword mapping
// ---------------------------------------------------------------------------

TEST_CASE("platform: capability keywords have colon prefix") {
    scl::VM vm;
    vm.init();
    // Verify the keyword format: all caps use ":name" format
    std::string err;

    // These should be true (valid keywords with correct prefix)
    err = vm.execute(make_chunk(
        "assert(capable_QMARK_(':terminal') == true)"));
    CHECK(err.empty());

    // Without the colon prefix, should be false (not a recognized keyword)
    err = vm.execute(make_chunk(
        "assert(capable_QMARK_('terminal') == false)"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(capable_QMARK_('filesystem') == false)"));
    CHECK(err.empty());

    vm.destroy();
}

TEST_CASE("platform: each capability maps to unique keyword") {
    scl::VM vm;
    vm.init();
    // All five desktop capabilities should be independently queryable
    std::string err = vm.execute(make_chunk(
        "local caps = {':terminal', ':filesystem', ':process', "
        "':network', ':hotreload'}\n"
        "local count = 0\n"
        "for _, kw in ipairs(caps) do\n"
        "  if capable_QMARK_(kw) then count = count + 1 end\n"
        "end\n"
        "assert(count == 5, 'all 5 desktop capabilities should be present')"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API table registration
// ---------------------------------------------------------------------------

TEST_CASE("platform: scl_io table is registered globally") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_io) == 'table', 'scl_io should be a global table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_io functions are registered") {
    scl::VM vm;
    vm.init();
    std::string err;

    err = vm.execute(make_chunk(
        "assert(type(scl_io.println) == 'function')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(scl_io.print) == 'function')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(scl_io.slurp) == 'function')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(scl_io.spit) == 'function')"));
    CHECK(err.empty());

    vm.destroy();
}

TEST_CASE("platform: scl_str table is registered globally") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_str) == 'table', 'scl_str should be a global table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_str functions are registered") {
    scl::VM vm;
    vm.init();
    std::string err;

    const char* fns[] = {
        "format", "split", "join", "trim",
        "starts_with_QMARK_", "ends_with_QMARK_",
        "replace", "upper", "lower", "length"
    };
    for (const char* fn : fns) {
        char lua[256];
        std::snprintf(lua, sizeof(lua),
            "assert(type(scl_str.%s) == 'function', 'scl_str.%s missing')",
            fn, fn);
        err = vm.execute(make_chunk(lua));
        CHECK(err.empty());
    }

    vm.destroy();
}

TEST_CASE("platform: scl_math table is registered globally") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_math) == 'table', 'scl_math should be a global table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_math functions are registered") {
    scl::VM vm;
    vm.init();
    std::string err;

    const char* fns[] = {
        "abs", "min", "max", "floor", "ceil", "round",
        "mod", "pow", "sqrt"
    };
    for (const char* fn : fns) {
        char lua[256];
        std::snprintf(lua, sizeof(lua),
            "assert(type(scl_math.%s) == 'function', 'scl_math.%s missing')",
            fn, fn);
        err = vm.execute(make_chunk(lua));
        CHECK(err.empty());
    }

    vm.destroy();
}

TEST_CASE("platform: scl_os table is registered globally") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_os) == 'table', 'scl_os should be a global table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_os functions are registered") {
    scl::VM vm;
    vm.init();
    std::string err;

    const char* fns[] = {"exit", "args", "exec", "env", "cwd"};
    for (const char* fn : fns) {
        char lua[256];
        std::snprintf(lua, sizeof(lua),
            "assert(type(scl_os.%s) == 'function', 'scl_os.%s missing')",
            fn, fn);
        err = vm.execute(make_chunk(lua));
        CHECK(err.empty());
    }

    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API modules in package.loaded (accessible via require)
// ---------------------------------------------------------------------------

TEST_CASE("platform: scl.io accessible via require") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local m = require('scl.io')\n"
        "assert(type(m) == 'table')\n"
        "assert(type(m.println) == 'function')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl.str accessible via require") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local m = require('scl.str')\n"
        "assert(type(m) == 'table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl.math accessible via require") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local m = require('scl.math')\n"
        "assert(type(m) == 'table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl.os accessible via require") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local m = require('scl.os')\n"
        "assert(type(m) == 'table')\n"
        "assert(type(m.exit) == 'function')"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Capability gating behavior
// ---------------------------------------------------------------------------

TEST_CASE("platform: scl_os.exec succeeds on desktop") {
    scl::VM vm;
    vm.init();
    // scl_os.exec requires SCL_CAP_PROCESS — present on desktop.
    // The function is fully implemented and runs the command via popen.
    std::string err = vm.execute(make_chunk(
        "local out = scl_os.exec('echo hi')\n"
        "assert(type(out) == 'string')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_os.env succeeds on desktop") {
    scl::VM vm;
    vm.init();
    // env is fully implemented; PATH should always exist on desktop
    std::string err = vm.execute(make_chunk(
        "local val = scl_os.env('PATH')\n"
        "assert(type(val) == 'string', 'PATH should be a string')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_os.cwd succeeds on desktop") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local dir = scl_os.cwd()\n"
        "assert(type(dir) == 'string')\n"
        "assert(#dir > 0, 'cwd should return a non-empty path')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_io.slurp errors on missing file") {
    scl::VM vm;
    vm.init();
    // slurp requires SCL_CAP_FILESYSTEM — present on desktop.
    // Reading a nonexistent file should error with "cannot read".
    std::string err = vm.execute(make_chunk(
        "scl_io.slurp('/nonexistent_path_for_scl_test.txt')"));
    CHECK_FALSE(err.empty());
    CHECK(err.find("cannot read") != std::string::npos);
    vm.destroy();
}

TEST_CASE("platform: scl_io.spit errors on invalid path") {
    scl::VM vm;
    vm.init();
    // Writing to a nonexistent directory should fail with "cannot write".
    std::string err = vm.execute(make_chunk(
        "scl_io.spit('/nonexistent_dir_for_scl_test/out.txt', 'data')"));
    CHECK_FALSE(err.empty());
    CHECK(err.find("cannot write") != std::string::npos);
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Sandbox — dangerous globals removed
// ---------------------------------------------------------------------------

TEST_CASE("platform: Lua io library is sandboxed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(io == nil, 'io should be sandboxed')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: Lua os library is sandboxed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(os == nil, 'os should be sandboxed')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: Lua debug library is sandboxed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(debug == nil, 'debug should be sandboxed')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: loadfile is sandboxed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(loadfile == nil, 'loadfile should be sandboxed')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: dofile is sandboxed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(dofile == nil, 'dofile should be sandboxed')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: safe globals remain available") {
    scl::VM vm;
    vm.init();
    std::string err;

    // Standard safe libs should still be available
    err = vm.execute(make_chunk(
        "assert(type(string) == 'table', 'string lib should remain')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(table) == 'table', 'table lib should remain')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(math) == 'table', 'math lib should remain')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(tonumber) == 'function', 'tonumber should remain')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(tostring) == 'function', 'tostring should remain')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(pcall) == 'function', 'pcall should remain')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(pairs) == 'function', 'pairs should remain')"));
    CHECK(err.empty());

    err = vm.execute(make_chunk(
        "assert(type(ipairs) == 'function', 'ipairs should remain')"));
    CHECK(err.empty());

    vm.destroy();
}

// ---------------------------------------------------------------------------
// scl_os.args behavior
// ---------------------------------------------------------------------------

TEST_CASE("platform: scl_os.args returns a table") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local a = scl_os.args()\n"
        "assert(type(a) == 'table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("platform: scl_os.exit function exists") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_os.exit) == 'function')"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// VM lifecycle
// ---------------------------------------------------------------------------

TEST_CASE("platform: VM double destroy is safe") {
    scl::VM vm;
    vm.init();
    vm.destroy();
    vm.destroy();
    CHECK(vm.state() == nullptr);
}

TEST_CASE("platform: VM state is nil before init") {
    scl::VM vm;
    CHECK(vm.state() == nullptr);
}

TEST_CASE("platform: VM can be reinitialized after destroy") {
    scl::VM vm;
    vm.init();
    CHECK(vm.state() != nullptr);
    vm.destroy();
    CHECK(vm.state() == nullptr);
    vm.init();
    CHECK(vm.state() != nullptr);
    // Verify it works after reinit
    std::string err = vm.execute(make_chunk("assert(1 + 1 == 2)"));
    CHECK(err.empty());
    vm.destroy();
}
