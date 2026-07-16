#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS
#include <doctest.h>
#include "reader.h"
#include "macro.h"
#include "codegen.h"
#include "vm.h"
#include "core/types.h"
#include <string>
#include <cstdio>
#include <cstring>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Build a LuaChunk from raw Lua source with no source mappings.
static scl::LuaChunk make_chunk(const char* lua_source) {
    return scl::LuaChunk{lua_source, {}};
}

/// Run SCL source through the full compilation pipeline:
/// reader -> macro expander -> codegen -> VM execute.
/// Returns empty string on success, or an error message.
static std::string run_scl(const std::string& source, scl::VM& vm) {
    auto read_result = scl::read_all(source, "<test>");
    if (!read_result.error.empty()) return read_result.error;
    scl::ExpanderState expander;
    auto expanded = scl::expand_all(read_result.forms, expander);
    auto chunk = scl::generate(expanded, "<test>");
    return vm.execute(chunk);
}

/// Run SCL source through the pipeline and load as a named module.
/// Use this for (ns ...) code that returns a module table.
static std::string run_scl_module(const std::string& source, scl::VM& vm,
                                  const std::string& mod_name) {
    auto read_result = scl::read_all(source, "<test>");
    if (!read_result.error.empty()) return read_result.error;
    scl::ExpanderState expander;
    auto expanded = scl::expand_all(read_result.forms, expander);
    auto chunk = scl::generate(expanded, "<test>");
    return vm.load_module(mod_name, chunk);
}

/// Execute raw Lua code against the VM and return the error string.
static std::string assert_lua(scl::VM& vm, const char* lua_code) {
    return vm.execute(make_chunk(lua_code));
}

/// Capture stdout output during a block of code.
/// Uses POSIX dup/dup2 with a temp file to redirect stdout.
struct StdoutCapture {
    int saved_fd = -1;
    FILE* temp = nullptr;

    void start() {
        std::fflush(stdout);
        saved_fd = dup(STDOUT_FILENO);
        temp = std::tmpfile();
        dup2(fileno(temp), STDOUT_FILENO);
    }

    std::string stop() {
        std::fflush(stdout);
        dup2(saved_fd, STDOUT_FILENO);
        close(saved_fd);
        saved_fd = -1;

        std::fseek(temp, 0, SEEK_SET);
        std::string result;
        char buf[256];
        while (std::fgets(buf, sizeof(buf), temp) != nullptr) {
            result += buf;
        }
        std::fclose(temp);
        temp = nullptr;
        return result;
    }
};

// ---------------------------------------------------------------------------
// Empty program
// ---------------------------------------------------------------------------

TEST_CASE("integration: empty program produces no error") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("", vm);
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Def
// ---------------------------------------------------------------------------

TEST_CASE("integration: def creates global value") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def x 42)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(x == 42, 'x should be 42')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: def with string value") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def greeting \"hello\")", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(greeting == 'hello')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: def with nil value") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def nothing nil)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(nothing == nil)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Defn + call
// ---------------------------------------------------------------------------

TEST_CASE("integration: defn and function call") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn add [a b] (+ a b))\n"
        "(def result (add 2 3))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 5, 'add(2,3) should be 5')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: defn with no args") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn forty-two [] 42)\n"
        "(def result (forty-two))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 42)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// If form
// ---------------------------------------------------------------------------

TEST_CASE("integration: if true branch") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn test-if [] (if true 1 2))\n"
        "(def result (test-if))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 1, 'if true should return 1')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: if false branch") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn test-if [] (if false 1 2))\n"
        "(def result (test-if))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 2, 'if false should return 2')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: if with expression test") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn abs-val [x] (if (< x 0) (- 0 x) x))\n"
        "(def result (abs-val -5))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 5)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: if without else branch") {
    scl::VM vm;
    vm.init();
    // if without else returns nil for false case
    std::string err = run_scl(
        "(defn maybe-val [x] (if (> x 0) x))\n"
        "(def r1 (maybe-val 5))\n"
        "(def r2 (maybe-val -1))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == 5)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == nil)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Let form
// ---------------------------------------------------------------------------

TEST_CASE("integration: let bindings") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn test-let [] (let [x 10 y 20] (+ x y)))\n"
        "(def result (test-let))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 30)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: nested let") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn test-nested [] (let [x 1] (let [y 2] (+ x y))))\n"
        "(def result (test-nested))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: let with computed bindings") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn test-let-comp []\n"
        "  (let [a 3 b (* a 2)] (+ a b)))\n"
        "(def result (test-let-comp))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 9)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Lambda fn
// ---------------------------------------------------------------------------

TEST_CASE("integration: lambda fn assigned to def") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def add (fn [a b] (+ a b)))\n"
        "(def result (add 10 20))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 30)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: lambda fn passed as argument") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn apply-fn [f x y] (f x y))\n"
        "(def result (apply-fn (fn [a b] (* a b)) 3 4))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 12)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Do form
// ---------------------------------------------------------------------------

TEST_CASE("integration: do block returns last value") {
    scl::VM vm;
    vm.init();
    // Use function calls as intermediate forms since bare literals
    // are not valid Lua statements.
    std::string err = run_scl(
        "(defn noop [] nil)\n"
        "(defn test-do [] (do (noop) (noop) 3))\n"
        "(def result (test-do))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: do block executes side effects") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def counter 0)\n"
        "(do\n"
        "  (lua \"counter = counter + 1\")\n"
        "  (lua \"counter = counter + 1\")\n"
        "  (lua \"counter = counter + 1\"))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(counter == 3)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Arithmetic operators
// ---------------------------------------------------------------------------

TEST_CASE("integration: addition") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def result (+ 1 2))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: subtraction") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def result (- 5 3))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 2)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: multiplication") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def result (* 2 3))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 6)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: division") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def result (/ 10 2))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 5)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: modulo") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def result (mod 10 3))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 1)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: n-ary addition folds left") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def result (+ 1 2 3 4))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 10)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: unary negation") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def result (- 5))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == -5)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Comparison operators
// ---------------------------------------------------------------------------

TEST_CASE("integration: less than") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (< 1 2))\n"
        "(def r2 (< 2 1))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: greater than") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (> 5 3))\n"
        "(def r2 (> 1 2))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: equality") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (= 1 1))\n"
        "(def r2 (= 1 2))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: not-equal") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (not= 1 2))\n"
        "(def r2 (not= 1 1))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: less than or equal") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (<= 1 1))\n"
        "(def r2 (<= 1 2))\n"
        "(def r3 (<= 2 1))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r3 == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: greater than or equal") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (>= 2 1))\n"
        "(def r2 (>= 1 1))\n"
        "(def r3 (>= 1 2))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r3 == false)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Boolean operators
// ---------------------------------------------------------------------------

TEST_CASE("integration: and operator") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (and true true))\n"
        "(def r2 (and true false))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: or operator") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def r1 (or false true))\n"
        "(def r2 (or false false))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == false)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Literal types
// ---------------------------------------------------------------------------

TEST_CASE("integration: boolean literals") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def t true)\n"
        "(def f false)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(t == true)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(f == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: string literals") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def s \"hello world\")", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(s == 'hello world')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: string with escapes") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def s \"line1\\nline2\")", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(s == 'line1\\nline2')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: keyword becomes string in Lua") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def k :foo)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(k == 'foo')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: negative number literal") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def n -42)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(n == -42)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: float literal") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def pi 3.14)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(math.abs(pi - 3.14) < 0.001)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Vector literal
// ---------------------------------------------------------------------------

TEST_CASE("integration: vector literal becomes Lua table") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def v [1 2 3])", vm);
    CHECK(err.empty());
    err = assert_lua(vm,
        "assert(type(v) == 'table')\n"
        "assert(v[1] == 1)\n"
        "assert(v[2] == 2)\n"
        "assert(v[3] == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: empty vector") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def v [])", vm);
    CHECK(err.empty());
    err = assert_lua(vm,
        "assert(type(v) == 'table')\n"
        "assert(#v == 0)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Map literal
// ---------------------------------------------------------------------------

TEST_CASE("integration: map literal becomes Lua table") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def m {:a 1 :b 2})", vm);
    CHECK(err.empty());
    err = assert_lua(vm,
        "assert(type(m) == 'table')\n"
        "assert(m['a'] == 1)\n"
        "assert(m['b'] == 2)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: empty map") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def m {})", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(type(m) == 'table')");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// String concatenation
// ---------------------------------------------------------------------------

TEST_CASE("integration: string concatenation with ..") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def result (.. \"hello\" \" \" \"world\"))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 'hello world')");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Namespace and modules
// ---------------------------------------------------------------------------

TEST_CASE("integration: namespace creates module table") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl_module(
        "(ns mymod)\n"
        "(defn greet [] 42)", vm, "mymod");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local m = require('mymod')\n"
        "assert(type(m) == 'table')\n"
        "assert(m.greet() == 42)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: require loads module") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl_module(
        "(ns mylib)\n"
        "(defn double [x] (* x 2))", vm, "mylib");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local m = require('mylib')\n"
        "assert(m.double(5) == 10)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: same-namespace function calls go through M table") {
    scl::VM vm;
    vm.init();
    // helper is called via M["helper"]() inside main, ensuring hot-reload safety
    std::string err = run_scl_module(
        "(ns myns)\n"
        "(defn helper [] 10)\n"
        "(defn main [] (helper))", vm, "myns");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local m = require('myns')\n"
        "assert(m.main() == 10)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: cross-module require via ns form") {
    scl::VM vm;
    vm.init();
    // Load dependency first
    std::string err = run_scl_module(
        "(ns dep)\n"
        "(defn value [] 99)", vm, "dep");
    CHECK(err.empty());
    // Load consumer that requires the dependency
    err = run_scl_module(
        "(ns app (:require [dep :as d]))\n"
        "(defn get-val [] (d/value))", vm, "app");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local a = require('app')\n"
        "assert(a['get-val']() == 99)");
    // Note: get-val is stored as M["get-val"] in Lua
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Try/catch
// ---------------------------------------------------------------------------

TEST_CASE("integration: try catch catches error") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def caught \"none\")\n"
        "(try\n"
        "  (lua \"error('boom')\")\n"
        "  nil\n"
        "  (catch e (lua \"caught = tostring(e)\")))", vm);
    CHECK(err.empty());
    err = assert_lua(vm,
        "assert(caught ~= 'none', 'error should have been caught')\n"
        "assert(string.find(caught, 'boom'), 'caught message should contain boom')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: try catch no error passes through") {
    scl::VM vm;
    vm.init();
    // Need an extra form after def so def is not in tail position
    // (def in tail position falls through to expression emission).
    std::string err = run_scl(
        "(def result 0)\n"
        "(try\n"
        "  (def result 42)\n"
        "  nil\n"
        "  (catch e (def result -1)))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 42)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Loop/recur
// ---------------------------------------------------------------------------

TEST_CASE("integration: simple loop recur") {
    scl::VM vm;
    vm.init();
    // Loop from 0 to 5, return the final value via lua interop.
    // loop is emitted as a statement, so add nil after it to
    // avoid tail-position expression emission.
    std::string err = run_scl(
        "(defn count-to-five []\n"
        "  (loop [i 0]\n"
        "    (lua \"if i >= 5 then return i end\")\n"
        "    (recur (+ i 1)))\n"
        "  nil)\n"
        "(def result (count-to-five))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 5)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: loop recur with accumulator") {
    scl::VM vm;
    vm.init();
    // Sum numbers, using lua interop for the termination condition.
    // Note: recur rebinds variables sequentially, so i updates before total.
    std::string err = run_scl(
        "(defn sum-to [n]\n"
        "  (loop [i 0 total 0]\n"
        "    (lua \"if i >= n then return total end\")\n"
        "    (recur (+ i 1) (+ total i)))\n"
        "  nil)\n"
        "(def result (sum-to 5))", vm);
    CHECK(err.empty());
    // Sequential rebinding: i updates before total in each iteration.
    // i=0,t=0 -> i=1,t=0+1=1 -> i=2,t=1+2=3 -> i=3,t=3+3=6
    // -> i=4,t=6+4=10 -> i=5,t=10+5=15 -> return 15
    err = assert_lua(vm, "assert(result == 15)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Lua interop
// ---------------------------------------------------------------------------

TEST_CASE("integration: lua interop sets globals") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(lua \"test_val = 42\")", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(test_val == 42)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: lua interop in function body") {
    scl::VM vm;
    vm.init();
    // lua interop as a statement sets a global; avoid return in
    // non-final position since Lua requires return to be last in a block.
    std::string err = run_scl(
        "(defn compute []\n"
        "  (lua \"local a = 10\")\n"
        "  (lua \"local b = 20\")\n"
        "  (lua \"_compute_result = a + b\")\n"
        "  nil)", vm);
    CHECK(err.empty());
    err = run_scl("(compute)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(_compute_result == 30)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Macros (full pipeline)
// ---------------------------------------------------------------------------

TEST_CASE("integration: define and use macro") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defmacro unless [test body] (if test nil body))\n"
        "(defn test-unless [] (unless false 42))\n"
        "(def result (test-unless))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 42)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: macro with auto-gensym") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defmacro save-and-return [val] (let [tmp# val] tmp#))\n"
        "(defn test-gensym [] (save-and-return 42))\n"
        "(def result (test-gensym))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 42)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: nested macro expansion") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defmacro when-true [test body] (if test body nil))\n"
        "(defmacro unless [test body] (when-true (not test) body))\n"
        "(defn test-nested-macro [] (unless false 99))\n"
        "(def result (test-nested-macro))", vm);
    CHECK(err.empty());
    // unless false -> when-true (not false) 99 -> if (not false) 99 nil
    // (not false) in Lua: not(false) = true, so returns 99
    err = assert_lua(vm, "assert(result == 99)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: docstring extraction") {
    // Docstring extraction works at the macro level.
    // The codegen does not yet handle defn with docstrings,
    // so we test the reader + expander portion of the pipeline.
    auto read_result = scl::read_all(
        "(defn foo \"my documentation\" [x] x)", "<test>");
    CHECK(read_result.error.empty());
    scl::ExpanderState expander;
    scl::expand_all(read_result.forms, expander);
    CHECK(expander.docstrings.count("foo") == 1);
    CHECK(expander.docstrings["foo"] == "my documentation");
}

// ---------------------------------------------------------------------------
// Host API
// ---------------------------------------------------------------------------

TEST_CASE("integration: io println produces output") {
    scl::VM vm;
    vm.init();

    StdoutCapture cap;
    cap.start();
    std::string err = run_scl(
        "(ns t (:require [scl.io :as io]))\n"
        "(io/println \"hello world\")", vm);
    std::string output = cap.stop();

    CHECK(err.empty());
    CHECK(output == "hello world\n");
    vm.destroy();
}

TEST_CASE("integration: io print without newline") {
    scl::VM vm;
    vm.init();

    StdoutCapture cap;
    cap.start();
    std::string err = run_scl(
        "(ns t (:require [scl.io :as io]))\n"
        "(io/print \"no newline\")", vm);
    std::string output = cap.stop();

    CHECK(err.empty());
    CHECK(output == "no newline");
    vm.destroy();
}

TEST_CASE("integration: multiple println calls") {
    scl::VM vm;
    vm.init();

    StdoutCapture cap;
    cap.start();
    std::string err = run_scl(
        "(ns t (:require [scl.io :as io]))\n"
        "(io/println \"line1\")\n"
        "(io/println \"line2\")", vm);
    std::string output = cap.stop();

    CHECK(err.empty());
    CHECK(output == "line1\nline2\n");
    vm.destroy();
}

TEST_CASE("integration: capable? returns true for desktop caps") {
    scl::VM vm;
    vm.init();
    // On desktop, all capabilities should be present.
    // The capable? function expects keyword strings with colon prefix.
    std::string err = run_scl(
        "(def r1 (capable? \":terminal\"))\n"
        "(def r2 (capable? \":filesystem\"))\n"
        "(def r3 (capable? \":process\"))\n"
        "(def r4 (capable? \":network\"))\n"
        "(def r5 (capable? \":hotreload\"))", vm);
    CHECK(err.empty());
    // Note: capable? is mangled to capable_QMARK_
    err = assert_lua(vm,
        "assert(r1 == true, ':terminal')\n"
        "assert(r2 == true, ':filesystem')\n"
        "assert(r3 == true, ':process')\n"
        "assert(r4 == true, ':network')\n"
        "assert(r5 == true, ':hotreload')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: capable? returns false for unknown keyword") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def result (capable? \":teleportation\"))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: host API tables accessible via require") {
    scl::VM vm;
    vm.init();
    // The VM registers modules in package.loaded, so require should work.
    std::string err = assert_lua(vm,
        "local io = require('scl.io')\n"
        "assert(type(io) == 'table')\n"
        "assert(type(io.println) == 'function')");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local str = require('scl.str')\n"
        "assert(type(str) == 'table')");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local m = require('scl.math')\n"
        "assert(type(m) == 'table')");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local os = require('scl.os')\n"
        "assert(type(os) == 'table')\n"
        "assert(type(os.exit) == 'function')");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API — scl.str
// ---------------------------------------------------------------------------

TEST_CASE("integration: scl.str/upper transforms string") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_str.upper('hello') == 'HELLO')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.str/lower transforms string") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_str.lower('HELLO') == 'hello')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.str/length returns string length") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_str.length('hello') == 5)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(scl_str.length('') == 0)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.str/trim removes whitespace") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_str.trim('  hello  ') == 'hello')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.str/split splits string") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local parts = scl_str.split('a,b,c', ',')\n"
        "assert(parts[1] == 'a')\n"
        "assert(parts[2] == 'b')\n"
        "assert(parts[3] == 'c')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.str/join joins array") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_str.join(',', {'a','b','c'}) == 'a,b,c')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.str/replace replaces substrings") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_str.replace('hello world', 'world', 'lua') == 'hello lua')");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.str/format replaces placeholders") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_str.format('hello {}!', 'world') == 'hello world!')");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API — scl.math
// ---------------------------------------------------------------------------

TEST_CASE("integration: scl.math/abs on negative number") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_math.abs(-5) == 5)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(scl_math.abs(3) == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.math/floor and ceil") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_math.floor(3.7) == 3)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(scl_math.ceil(3.2) == 4)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.math/min and max") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_math.min(3, 7) == 3)\n"
        "assert(scl_math.max(3, 7) == 7)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.math/round") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_math.round(3.4) == 3)\n"
        "assert(scl_math.round(3.5) == 4)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.math/pow and sqrt") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_math.pow(2, 3) == 8)\n"
        "assert(scl_math.sqrt(9) == 3)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API — scl.coll
// ---------------------------------------------------------------------------

TEST_CASE("integration: scl.coll/first on array") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_coll.first({10, 20, 30}) == 10)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/count on array") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_coll.count({1, 2, 3, 4}) == 4)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/empty? on empty and non-empty") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_coll.empty_QMARK_({}) == true)\n"
        "assert(scl_coll.empty_QMARK_({1}) == false)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/rest returns tail") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local r = scl_coll.rest({10, 20, 30})\n"
        "assert(r[1] == 20)\n"
        "assert(r[2] == 30)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/conj appends to array") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local r = scl_coll.conj({1, 2}, 3)\n"
        "assert(r[3] == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/map transforms elements") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local r = scl_coll.map(function(x) return x * 2 end, {1, 2, 3})\n"
        "assert(r[1] == 2)\n"
        "assert(r[2] == 4)\n"
        "assert(r[3] == 6)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/filter selects elements") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local r = scl_coll.filter(function(x) return x > 2 end, {1, 2, 3, 4})\n"
        "assert(#r == 2)\n"
        "assert(r[1] == 3)\n"
        "assert(r[2] == 4)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/reduce folds array") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local sum = scl_coll.reduce(function(a, b) return a + b end, 0, {1, 2, 3})\n"
        "assert(sum == 6)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/reverse reverses array") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local r = scl_coll.reverse({1, 2, 3})\n"
        "assert(r[1] == 3)\n"
        "assert(r[2] == 2)\n"
        "assert(r[3] == 1)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/keys and vals") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local t = {a=1, b=2}\n"
        "local k = scl_coll.keys(t)\n"
        "assert(#k == 2)\n"
        "local v = scl_coll.vals(t)\n"
        "assert(#v == 2)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/get retrieves value") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_coll.get({a=42}, 'a') == 42)\n"
        "assert(scl_coll.get({a=42}, 'b') == nil)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/assoc sets value") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local t = scl_coll.assoc({a=1}, 'b', 2)\n"
        "assert(t.a == 1)\n"
        "assert(t.b == 2)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/merge combines tables") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local t = scl_coll.merge({a=1}, {b=2})\n"
        "assert(t.a == 1)\n"
        "assert(t.b == 2)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/sort sorts array") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "local r = scl_coll.sort({3, 1, 2})\n"
        "assert(r[1] == 1)\n"
        "assert(r[2] == 2)\n"
        "assert(r[3] == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: scl.coll/contains? checks membership") {
    scl::VM vm;
    vm.init();
    std::string err = assert_lua(vm,
        "assert(scl_coll.contains_QMARK_({a=1}, 'a') == true)\n"
        "assert(scl_coll.contains_QMARK_({a=1}, 'b') == false)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Host API — scl.fs
// ---------------------------------------------------------------------------

TEST_CASE("integration: scl.fs/exists? on known path") {
    scl::VM vm;
    vm.init();
    // The build.zig file should exist in the project root
    std::string err = assert_lua(vm,
        "assert(scl_fs.exists_QMARK_('build.zig') == true)");
    CHECK(err.empty());
    err = assert_lua(vm,
        "assert(scl_fs.exists_QMARK_('/nonexistent_path_xyz.txt') == false)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Error handling
// ---------------------------------------------------------------------------

TEST_CASE("integration: reader syntax error on unbalanced parens") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def x (+ 1 2)", vm);
    CHECK_FALSE(err.empty());
    // Error should reference the test file and contain useful info
    CHECK(err.find("<test>") != std::string::npos);
    vm.destroy();
}

TEST_CASE("integration: reader error on unexpected closing paren") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(")", vm);
    CHECK_FALSE(err.empty());
    vm.destroy();
}

TEST_CASE("integration: reader error on odd map count") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("{:a 1 :b}", vm);
    CHECK_FALSE(err.empty());
    vm.destroy();
}

TEST_CASE("integration: reader error on unterminated string") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("\"unterminated", vm);
    CHECK_FALSE(err.empty());
    vm.destroy();
}

TEST_CASE("integration: runtime type error") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(+ 1 \"hello\")", vm);
    CHECK_FALSE(err.empty());
    vm.destroy();
}

TEST_CASE("integration: undefined variable causes runtime error") {
    scl::VM vm;
    vm.init();
    // Using undefined var in arithmetic triggers a nil arithmetic error
    std::string err = run_scl("(+ undefined-var 1)", vm);
    CHECK_FALSE(err.empty());
    vm.destroy();
}

TEST_CASE("integration: source map rewrites error locations") {
    scl::VM vm;
    vm.init();
    // Run code that will produce a runtime error.
    // The error message should reference the SCL source file, not Lua internals.
    std::string err = run_scl(
        "(def x nil)\n"
        "(+ x 1)", vm);
    CHECK_FALSE(err.empty());
    // Error should contain the SCL file path from the source map
    CHECK(err.find("<test>") != std::string::npos);
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Multi-arity defn
// ---------------------------------------------------------------------------

TEST_CASE("integration: multi-arity defn dispatches by arg count") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn foo ([x] x) ([x y] (+ x y)))\n"
        "(def r1 (foo 5))\n"
        "(def r2 (foo 2 3))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == 5)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == 5)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: multi-arity defn with different arities") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn calc ([x] (* x 2)) ([x y] (+ x y)) ([x y z] (+ x (+ y z))))\n"
        "(def r1 (calc 5))\n"
        "(def r2 (calc 2 3))\n"
        "(def r3 (calc 1 2 3))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r1 == 10)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r2 == 5)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(r3 == 6)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: multi-arity wrong arity returns nil") {
    scl::VM vm;
    vm.init();
    // No matching arity falls through the if/elseif chain, returning nil
    std::string err = run_scl(
        "(defn foo ([x] x) ([x y] (+ x y)))\n"
        "(def result (foo 1 2 3))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == nil)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Edge cases
// ---------------------------------------------------------------------------

TEST_CASE("integration: multiple top-level forms all execute") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def a 1)\n"
        "(def b 2)\n"
        "(def c 3)", vm);
    CHECK(err.empty());
    err = assert_lua(vm,
        "assert(a == 1)\n"
        "assert(b == 2)\n"
        "assert(c == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: nested function calls") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def result (+ (+ 1 2) (+ 3 4)))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 10)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: deeply nested arithmetic") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(def result (* (+ 1 2) (- 10 (/ 8 2))))", vm);
    CHECK(err.empty());
    // (+ 1 2) = 3, (/ 8 2) = 4, (- 10 4) = 6, (* 3 6) = 18
    err = assert_lua(vm, "assert(result == 18)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: shebang line skipped") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "#!/usr/bin/env scl\n"
        "(def x 1)", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(x == 1)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: comments are ignored") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "; this is a comment\n"
        "(def x 42)\n"
        "; another comment", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(x == 42)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: commas as whitespace") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl("(def v [1, 2, 3])", vm);
    CHECK(err.empty());
    err = assert_lua(vm,
        "assert(v[1] == 1)\n"
        "assert(v[2] == 2)\n"
        "assert(v[3] == 3)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: identifier mangling preserves semantics") {
    scl::VM vm;
    vm.init();
    // Hyphens become underscores, ? becomes _QMARK_, ! becomes _BANG_
    std::string err = run_scl(
        "(defn my-func [x] x)\n"
        "(def result (my-func 42))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 42)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: question mark in identifier") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn valid? [x] (> x 0))\n"
        "(def result (valid? 5))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == true)");
    CHECK(err.empty());
    vm.destroy();
}

TEST_CASE("integration: bang in identifier") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn reset! [] 0)\n"
        "(def result (reset!))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 0)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Recursion
// ---------------------------------------------------------------------------

TEST_CASE("integration: recursive function") {
    scl::VM vm;
    vm.init();
    std::string err = run_scl(
        "(defn factorial [n]\n"
        "  (if (<= n 1)\n"
        "    1\n"
        "    (* n (factorial (- n 1)))))\n"
        "(def result (factorial 5))", vm);
    CHECK(err.empty());
    err = assert_lua(vm, "assert(result == 120)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Sandbox
// ---------------------------------------------------------------------------

TEST_CASE("integration: sandboxed globals are nil") {
    scl::VM vm;
    vm.init();
    // Verify that dangerous Lua globals are sandboxed
    std::string err = assert_lua(vm, "assert(io == nil)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(os == nil)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(debug == nil)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(loadfile == nil)");
    CHECK(err.empty());
    err = assert_lua(vm, "assert(dofile == nil)");
    CHECK(err.empty());
    vm.destroy();
}

// ---------------------------------------------------------------------------
// Module reload
// ---------------------------------------------------------------------------

TEST_CASE("integration: module can be cleared and reloaded") {
    scl::VM vm;
    vm.init();

    std::string err = run_scl_module(
        "(ns hotmod) (defn val [] 1)", vm, "hotmod");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local m = require('hotmod')\n"
        "assert(m.val() == 1)");
    CHECK(err.empty());

    // Clear and reload with new implementation
    vm.clear_module("hotmod");
    err = run_scl_module(
        "(ns hotmod) (defn val [] 2)", vm, "hotmod");
    CHECK(err.empty());
    err = assert_lua(vm,
        "local m = require('hotmod')\n"
        "assert(m.val() == 2)");
    CHECK(err.empty());

    vm.destroy();
}

// ---------------------------------------------------------------------------
// Execute main
// ---------------------------------------------------------------------------

TEST_CASE("integration: execute_main calls main function") {
    scl::VM vm;
    vm.init();

    // lua interop cannot be in tail position, so add nil after it.
    auto read_result = scl::read_all(
        "(ns app)\n"
        "(defn main [args]\n"
        "  (lua \"_main_called = true\")\n"
        "  nil)", "<test>");
    CHECK(read_result.error.empty());
    scl::ExpanderState expander;
    auto expanded = scl::expand_all(read_result.forms, expander);
    auto chunk = scl::generate(expanded, "<test>");

    std::string err = vm.execute_main(chunk, {"arg1", "arg2"});
    CHECK(err.empty());
    err = assert_lua(vm, "assert(_main_called == true)");
    CHECK(err.empty());

    vm.destroy();
}
