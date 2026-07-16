#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS
#include <doctest.h>
#include "macro.h"

using namespace scl;

/// Build a defmacro form: (defmacro when [test body] (list 'if test body nil))
static SExpr make_when_defmacro() {
    // body: (if test body nil)
    auto body = make_list({
        make_atom("if"),
        make_atom("test"),
        make_atom("body"),
        make_nil()
    });

    // params: [test body]
    auto params = make_vector({make_atom("test"), make_atom("body")});

    return make_list({
        make_atom("defmacro"),
        make_atom("when"),
        params,
        body
    });
}

TEST_CASE("macro: register defmacro") {
    ExpanderState state;
    std::vector<SExpr> forms = {make_when_defmacro()};

    auto result = expand_all(forms, state);

    CHECK(state.macros.count("when") == 1);
    CHECK(state.macros["when"].params.size() == 2);
    CHECK(state.macros["when"].params[0] == "test");
    CHECK(state.macros["when"].params[1] == "body");

    // defmacro should be removed from output.
    CHECK(result.empty());
}

TEST_CASE("macro: expand simple macro call") {
    ExpanderState state;

    // Register the 'when' macro first.
    std::vector<SExpr> defs = {make_when_defmacro()};
    expand_all(defs, state);

    // Now expand: (when true (println "hi"))
    auto call = make_list({
        make_atom("when"),
        make_atom("true"),
        make_list({make_atom("println"), make_string("hi")})
    });
    std::vector<SExpr> forms = {call};
    auto result = expand_all(forms, state);

    REQUIRE(result.size() == 1);
    // Should be: (if true (println "hi") nil)
    auto& expanded = result[0];
    CHECK(expanded.type == SExprType::List);
    REQUIRE(expanded.children.size() == 4);
    CHECK(expanded.children[0].value == "if");
    CHECK(expanded.children[1].value == "true");
    CHECK(expanded.children[2].type == SExprType::List);
    CHECK(expanded.children[2].children[0].value == "println");
    CHECK(expanded.children[3].type == SExprType::Nil);
}

TEST_CASE("macro: auto-gensym produces unique names") {
    ExpanderState state;

    // Macro with gensym in body: (defmacro gs [x] (let [x# x] x#))
    auto body = make_list({
        make_atom("let"),
        make_vector({make_atom("x#"), make_atom("x")}),
        make_atom("x#")
    });
    auto defm = make_list({
        make_atom("defmacro"),
        make_atom("gs"),
        make_vector({make_atom("x")}),
        body
    });
    std::vector<SExpr> defs = {defm};
    expand_all(defs, state);

    // First call — should get x_G0.
    auto call1 = make_list({make_atom("gs"), make_atom("a")});
    auto r1 = expand_all({call1}, state);
    REQUIRE(r1.size() == 1);
    // (let [x_G0 a] x_G0)
    auto& let1 = r1[0];
    CHECK(let1.children[1].children[0].value == "x_G0");
    CHECK(let1.children[2].value == "x_G0");

    // Second call — should get x_G1.
    auto call2 = make_list({make_atom("gs"), make_atom("b")});
    auto r2 = expand_all({call2}, state);
    REQUIRE(r2.size() == 1);
    auto& let2 = r2[0];
    CHECK(let2.children[1].children[0].value == "x_G1");
    CHECK(let2.children[2].value == "x_G1");
}

TEST_CASE("macro: same gensym within one expansion") {
    ExpanderState state;

    // Macro with two uses of x#: (defmacro dup [v] (do x# x#))
    auto body = make_list({
        make_atom("do"),
        make_atom("x#"),
        make_atom("x#")
    });
    auto defm = make_list({
        make_atom("defmacro"),
        make_atom("dup"),
        make_vector({make_atom("v")}),
        body
    });
    expand_all({defm}, state);

    auto call = make_list({make_atom("dup"), make_atom("a")});
    auto result = expand_all({call}, state);

    REQUIRE(result.size() == 1);
    auto& expanded = result[0];
    // Both x# references should map to the same generated name.
    CHECK(expanded.children[1].value == expanded.children[2].value);
    // And it should follow the x_GN pattern.
    CHECK(expanded.children[1].value.find("x_G") == 0);
}

TEST_CASE("macro: nested expansion") {
    ExpanderState state;

    // Register 'when': (defmacro when [test body] (if test body nil))
    expand_all({make_when_defmacro()}, state);

    // Register 'unless': (defmacro unless [test body] (when (not test) body))
    auto unless_body = make_list({
        make_atom("when"),
        make_list({make_atom("not"), make_atom("test")}),
        make_atom("body")
    });
    auto unless_def = make_list({
        make_atom("defmacro"),
        make_atom("unless"),
        make_vector({make_atom("test"), make_atom("body")}),
        unless_body
    });
    expand_all({unless_def}, state);

    // (unless false (println "hi")) should fully expand through both macros.
    auto call = make_list({
        make_atom("unless"),
        make_atom("false"),
        make_list({make_atom("println"), make_string("hi")})
    });
    auto result = expand_all({call}, state);

    REQUIRE(result.size() == 1);
    // unless -> (when (not false) (println "hi"))
    // when   -> (if (not false) (println "hi") nil)
    auto& expanded = result[0];
    CHECK(expanded.children[0].value == "if");
    CHECK(expanded.children[1].type == SExprType::List);
    CHECK(expanded.children[1].children[0].value == "not");
    CHECK(expanded.children[3].type == SExprType::Nil);
}

TEST_CASE("macro: docstring extraction from defn") {
    ExpanderState state;

    // (defn foo "my doc" [x] x)
    auto defn_form = make_list({
        make_atom("defn"),
        make_atom("foo"),
        make_string("my doc"),
        make_vector({make_atom("x")}),
        make_atom("x")
    });
    auto result = expand_all({defn_form}, state);

    CHECK(result.size() == 1);
    CHECK(state.docstrings.count("foo") == 1);
    CHECK(state.docstrings["foo"] == "my doc");
}

TEST_CASE("macro: defn without docstring") {
    ExpanderState state;

    // (defn foo [x] x)
    auto defn_form = make_list({
        make_atom("defn"),
        make_atom("foo"),
        make_vector({make_atom("x")}),
        make_atom("x")
    });
    auto result = expand_all({defn_form}, state);

    CHECK(result.size() == 1);
    CHECK(state.docstrings.count("foo") == 0);
}

TEST_CASE("macro: non-macro forms pass through unchanged") {
    ExpanderState state;

    auto form = make_list({
        make_atom("+"),
        make_number("1"),
        make_number("2")
    });
    auto result = expand_all({form}, state);

    REQUIRE(result.size() == 1);
    CHECK(result[0].children[0].value == "+");
    CHECK(result[0].children[1].value == "1");
    CHECK(result[0].children[2].value == "2");
}

TEST_CASE("macro: depth limit prevents infinite recursion") {
    ExpanderState state;

    // Self-referencing macro: (defmacro inf [] (inf))
    auto body = make_list({make_atom("inf")});
    auto defm = make_list({
        make_atom("defmacro"),
        make_atom("inf"),
        make_vector({}),
        body
    });
    expand_all({defm}, state);

    // Calling (inf) should not crash — it should stop at the depth limit.
    auto call = make_list({make_atom("inf")});
    auto result = expand_all({call}, state);

    // Should return something (the un-expanded tail) rather than crashing.
    CHECK(result.size() == 1);
}
