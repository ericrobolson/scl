#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS
#include <doctest.h>
#include "reader.h"

using namespace scl;

// ---------------------------------------------------------------------------
// Atoms
// ---------------------------------------------------------------------------

TEST_CASE("parse simple atom") {
    auto r = read_all("hello", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Atom);
    CHECK(r.forms[0].value == "hello");
}

// ---------------------------------------------------------------------------
// Numbers
// ---------------------------------------------------------------------------

TEST_CASE("parse integer") {
    auto r = read_all("42", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Number);
    CHECK(r.forms[0].value == "42");
}

TEST_CASE("parse float") {
    auto r = read_all("3.14", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Number);
    CHECK(r.forms[0].value == "3.14");
}

// ---------------------------------------------------------------------------
// Strings
// ---------------------------------------------------------------------------

TEST_CASE("parse string literal") {
    auto r = read_all("\"hello\"", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::String);
    CHECK(r.forms[0].value == "hello");
}

TEST_CASE("string escapes") {
    auto r = read_all("\"hello\\nworld\"", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::String);
    CHECK(r.forms[0].value == "hello\nworld");
}

// ---------------------------------------------------------------------------
// Keywords
// ---------------------------------------------------------------------------

TEST_CASE("parse keyword") {
    auto r = read_all(":foo", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Keyword);
    CHECK(r.forms[0].value == "foo");
}

// ---------------------------------------------------------------------------
// Lists
// ---------------------------------------------------------------------------

TEST_CASE("parse list") {
    auto r = read_all("(+ 1 2)", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::List);
    REQUIRE(r.forms[0].children.size() == 3);
    CHECK(r.forms[0].children[0].type == SExprType::Atom);
    CHECK(r.forms[0].children[0].value == "+");
    CHECK(r.forms[0].children[1].type == SExprType::Number);
    CHECK(r.forms[0].children[1].value == "1");
    CHECK(r.forms[0].children[2].type == SExprType::Number);
    CHECK(r.forms[0].children[2].value == "2");
}

// ---------------------------------------------------------------------------
// Vectors
// ---------------------------------------------------------------------------

TEST_CASE("parse vector") {
    auto r = read_all("[1 2 3]", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Vector);
    REQUIRE(r.forms[0].children.size() == 3);
    CHECK(r.forms[0].children[0].value == "1");
    CHECK(r.forms[0].children[1].value == "2");
    CHECK(r.forms[0].children[2].value == "3");
}

// ---------------------------------------------------------------------------
// Maps
// ---------------------------------------------------------------------------

TEST_CASE("parse map") {
    auto r = read_all("{:a 1 :b 2}", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Map);
    REQUIRE(r.forms[0].children.size() == 4);
    CHECK(r.forms[0].children[0].type == SExprType::Keyword);
    CHECK(r.forms[0].children[0].value == "a");
    CHECK(r.forms[0].children[1].type == SExprType::Number);
    CHECK(r.forms[0].children[1].value == "1");
}

// ---------------------------------------------------------------------------
// Nested structures
// ---------------------------------------------------------------------------

TEST_CASE("parse nested") {
    auto r = read_all("(defn foo [x] (+ x 1))", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    auto& top = r.forms[0];
    CHECK(top.type == SExprType::List);
    REQUIRE(top.children.size() == 4);
    CHECK(top.children[0].value == "defn");
    CHECK(top.children[1].value == "foo");
    CHECK(top.children[2].type == SExprType::Vector);
    REQUIRE(top.children[2].children.size() == 1);
    CHECK(top.children[3].type == SExprType::List);
    REQUIRE(top.children[3].children.size() == 3);
}

// ---------------------------------------------------------------------------
// Quote
// ---------------------------------------------------------------------------

TEST_CASE("parse quote") {
    auto r = read_all("'foo", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::List);
    REQUIRE(r.forms[0].children.size() == 2);
    CHECK(r.forms[0].children[0].type == SExprType::Atom);
    CHECK(r.forms[0].children[0].value == "quote");
    CHECK(r.forms[0].children[1].type == SExprType::Atom);
    CHECK(r.forms[0].children[1].value == "foo");
}

// ---------------------------------------------------------------------------
// Bool and Nil
// ---------------------------------------------------------------------------

TEST_CASE("parse bool true") {
    auto r = read_all("true", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Bool);
    CHECK(r.forms[0].value == "true");
}

TEST_CASE("parse bool false") {
    auto r = read_all("false", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Bool);
    CHECK(r.forms[0].value == "false");
}

TEST_CASE("parse nil") {
    auto r = read_all("nil", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Nil);
    CHECK(r.forms[0].value == "nil");
}

// ---------------------------------------------------------------------------
// Comments
// ---------------------------------------------------------------------------

TEST_CASE("skip line comments") {
    auto r = read_all("; comment\n42", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Number);
    CHECK(r.forms[0].value == "42");
}

// ---------------------------------------------------------------------------
// Shebang
// ---------------------------------------------------------------------------

TEST_CASE("skip shebang") {
    auto r = read_all("#!/usr/bin/env scl\n(println)", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::List);
    REQUIRE(r.forms[0].children.size() == 1);
    CHECK(r.forms[0].children[0].value == "println");
}

// ---------------------------------------------------------------------------
// Commas as whitespace
// ---------------------------------------------------------------------------

TEST_CASE("commas as whitespace") {
    auto r = read_all("[1, 2, 3]", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].type == SExprType::Vector);
    REQUIRE(r.forms[0].children.size() == 3);
}

// ---------------------------------------------------------------------------
// Error cases
// ---------------------------------------------------------------------------

TEST_CASE("error on unbalanced paren") {
    auto r = read_all("(foo", "<test>");
    CHECK_FALSE(r.error.empty());
}

TEST_CASE("error on odd map count") {
    auto r = read_all("{:a}", "<test>");
    CHECK_FALSE(r.error.empty());
}

// ---------------------------------------------------------------------------
// Multiple top-level forms
// ---------------------------------------------------------------------------

TEST_CASE("multiple top-level forms") {
    auto r = read_all("(a) (b)", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 2);
    CHECK(r.forms[0].type == SExprType::List);
    CHECK(r.forms[1].type == SExprType::List);
}

// ---------------------------------------------------------------------------
// Source location tracking
// ---------------------------------------------------------------------------

TEST_CASE("source location tracking") {
    auto r = read_all("(a\n  b)", "<test>");
    CHECK(r.error.empty());
    REQUIRE(r.forms.size() == 1);
    CHECK(r.forms[0].loc.file == "<test>");
    CHECK(r.forms[0].loc.line == 1);
    CHECK(r.forms[0].loc.col == 1);
    // 'b' is on line 2, col 3
    REQUIRE(r.forms[0].children.size() == 2);
    CHECK(r.forms[0].children[1].loc.line == 2);
    CHECK(r.forms[0].children[1].loc.col == 3);
}
