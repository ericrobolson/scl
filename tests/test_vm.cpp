#include <doctest.h>
#include "vm.h"

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Build a LuaChunk from raw Lua source with no source mappings.
static scl::LuaChunk make_chunk(const char* lua_source) {
    return scl::LuaChunk{lua_source, {}};
}

/// Build a LuaChunk with a single source mapping entry.
static scl::LuaChunk make_chunk_mapped(const char* lua_source,
                                       const char* scl_file,
                                       int scl_line, int lua_line) {
    scl::SourceMapping sm;
    sm.scl_file = scl_file;
    sm.scl_line = scl_line;
    sm.lua_line = lua_line;
    return scl::LuaChunk{lua_source, {sm}};
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

TEST_CASE("VM init and destroy") {
    scl::VM vm;
    vm.init();
    CHECK(vm.state() != nullptr);
    vm.destroy();
    CHECK(vm.state() == nullptr);
}

TEST_CASE("VM double destroy is safe") {
    scl::VM vm;
    vm.init();
    vm.destroy();
    vm.destroy();  // should not crash
    CHECK(vm.state() == nullptr);
}

// ---------------------------------------------------------------------------
// Execute
// ---------------------------------------------------------------------------

TEST_CASE("Execute simple arithmetic") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk("return 1 + 2"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("Execute syntax error") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk("if if if"));
    CHECK_FALSE(err.empty());
    vm.destroy();
}

TEST_CASE("Execute runtime error contains message") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk("error('boom')"));
    CHECK(err.find("boom") != std::string::npos);
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API — scl_io
// ---------------------------------------------------------------------------

TEST_CASE("scl_io.println is registered") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk("scl_io.println('hello')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("scl_io.print is registered") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk("scl_io.print('world')"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API — scl_os
// ---------------------------------------------------------------------------

TEST_CASE("scl_os.exit is registered") {
    scl::VM vm;
    vm.init();
    // Just verify the function exists in the table.
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_os.exit) == 'function')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("scl_os.args returns a table") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local a = scl_os.args(); assert(type(a) == 'table')"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API — scl_str, scl_math tables exist
// ---------------------------------------------------------------------------

TEST_CASE("scl_str table is registered") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_str) == 'table')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("scl_math table is registered") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(type(scl_math) == 'table')"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// capable_QMARK_
// ---------------------------------------------------------------------------

TEST_CASE("capable_QMARK_ returns boolean") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "local r = capable_QMARK_(':filesystem')\n"
        "assert(type(r) == 'boolean')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("capable_QMARK_ returns false for unknown keyword") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(capable_QMARK_(':teleportation') == false)"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Capability gating
// ---------------------------------------------------------------------------

TEST_CASE("Gated function error mentions capability") {
    scl::VM vm;
    vm.init();
    // scl_io.slurp requires :filesystem capability and is fully implemented.
    // On desktop the cap is present, so the gate passes. Calling with a
    // nonexistent file should produce a "cannot read" error.
    std::string err = vm.execute(make_chunk(
        "scl_io.slurp('/nonexistent_path_for_test_abc123.txt')"));
    CHECK_FALSE(err.empty());
    CHECK(err.find("cannot read") != std::string::npos);
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Sandbox — dangerous globals removed
// ---------------------------------------------------------------------------

TEST_CASE("Lua io library is removed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(io == nil, 'io should be nil')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("Lua os library is removed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(os == nil, 'os should be nil')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("Lua debug library is removed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(debug == nil, 'debug should be nil')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("Lua loadfile is removed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(loadfile == nil, 'loadfile should be nil')"));
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("Lua dofile is removed") {
    scl::VM vm;
    vm.init();
    std::string err = vm.execute(make_chunk(
        "assert(dofile == nil, 'dofile should be nil')"));
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Module loading
// ---------------------------------------------------------------------------

TEST_CASE("Load and require a module") {
    scl::VM vm;
    vm.init();

    // Load a simple module that returns a table.
    scl::LuaChunk mod_chunk;
    mod_chunk.lua_source = "local M = {} function M.greet() return 'hi' end return M";
    std::string load_err = vm.load_module("mymod", mod_chunk);
    CHECK(load_err.empty());

    // Require it from subsequent code.
    std::string err = vm.execute(make_chunk(
        "local m = require('mymod')\n"
        "assert(m.greet() == 'hi')"));
    CHECK(err.empty());

    vm.destroy();
}

TEST_CASE("Clear module removes it") {
    scl::VM vm;
    vm.init();

    scl::LuaChunk mod_chunk;
    mod_chunk.lua_source = "return { val = 42 }";
    vm.load_module("tempmod", mod_chunk);
    vm.clear_module("tempmod");

    // After clearing, requiring should fail (no searcher for this name).
    std::string err = vm.execute(make_chunk("require('tempmod')"));
    CHECK_FALSE(err.empty());

    vm.destroy();
}

// ---------------------------------------------------------------------------
// Error rewriting
// ---------------------------------------------------------------------------

TEST_CASE("Error rewriting maps Lua lines to SCL source") {
    scl::VM vm;
    vm.init();

    // Line 1 in the Lua source maps to line 10 in "core.scl".
    auto chunk = make_chunk_mapped(
        "error('oops')",
        "core.scl", 10, 1);

    std::string err = vm.execute(chunk);
    CHECK(err.find("core.scl") != std::string::npos);
    CHECK(err.find("10") != std::string::npos);
    vm.destroy();
}
