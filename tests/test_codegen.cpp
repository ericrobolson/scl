#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS
#include <doctest.h>
#include "codegen.h"
#include "reader.h"

using namespace scl;

/// Parse SCL source and generate Lua.
static std::string gen(const std::string& source) {
    auto result = read_all(source, "test.scl");
    REQUIRE(result.error.empty());
    auto chunk = generate(result.forms, "test.scl");
    return chunk.lua_source;
}

/// Parse SCL source wrapped in a namespace and generate Lua.
static std::string gen_ns(const std::string& body_source) {
    std::string full = "(ns test-ns)\n" + body_source;
    return gen(full);
}

TEST_CASE("codegen: simple function call") {
    auto lua = gen("(println \"hello\")");
    CHECK(lua.find("println(\"hello\")") != std::string::npos);
}

TEST_CASE("codegen: arithmetic operators") {
    auto lua = gen("(+ 1 2)");
    CHECK(lua.find("(1 + 2)") != std::string::npos);
}

TEST_CASE("codegen: def inside ns") {
    auto lua = gen_ns("(def x 42)");
    CHECK(lua.find("M[\"x\"] = 42") != std::string::npos);
}

TEST_CASE("codegen: defn inside ns") {
    auto lua = gen_ns("(defn greet [name] (println name))");
    CHECK(lua.find("M[\"greet\"] = function(name)") != std::string::npos);
}

TEST_CASE("codegen: ns with require") {
    auto lua = gen("(ns foo (:require [bar :as b]))");
    CHECK(lua.find("local _b = require(\"bar\")") != std::string::npos);
}

TEST_CASE("codegen: module pattern") {
    auto lua = gen("(ns foo)");
    CHECK(lua.find("local M = {}") != std::string::npos);
    CHECK(lua.find("return M") != std::string::npos);
}

TEST_CASE("codegen: if form") {
    auto lua = gen("(if true 1 2)");
    CHECK(lua.find("if true then") != std::string::npos);
    CHECK(lua.find("else") != std::string::npos);
}

TEST_CASE("codegen: let form") {
    auto lua = gen("(let [x 1] x)");
    CHECK(lua.find("local x = 1") != std::string::npos);
}

TEST_CASE("codegen: lambda") {
    auto lua = gen("(fn [x] x)");
    CHECK(lua.find("function(x)") != std::string::npos);
}

TEST_CASE("codegen: lua interop") {
    auto lua = gen("(lua \"print(42)\")");
    CHECK(lua.find("print(42)") != std::string::npos);
}

TEST_CASE("codegen: source map comments") {
    auto lua = gen("(def x 1)");
    CHECK(lua.find("-- @scl:") != std::string::npos);
}

TEST_CASE("codegen: bool and nil atoms") {
    auto lua_true = gen("true");
    CHECK(lua_true.find("true") != std::string::npos);
    auto lua_nil = gen("nil");
    CHECK(lua_nil.find("nil") != std::string::npos);
}

TEST_CASE("codegen: keywords emit as strings") {
    auto lua = gen(":foo");
    CHECK(lua.find("\"foo\"") != std::string::npos);
}

TEST_CASE("codegen: vector literal") {
    auto lua = gen("[1 2 3]");
    CHECK(lua.find("{1, 2, 3}") != std::string::npos);
}

TEST_CASE("codegen: map literal") {
    auto lua = gen("{:a 1}");
    CHECK(lua.find("[\"a\"] = 1") != std::string::npos);
}

TEST_CASE("codegen: hot-reload safe calls") {
    auto lua = gen("(ns foo (:require [bar :as b]))\n(b/greet \"hi\")");
    CHECK(lua.find("_b[\"greet\"](\"hi\")") != std::string::npos);
}
