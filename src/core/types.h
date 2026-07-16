#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

namespace scl {

enum class SExprType : uint8_t {
    List,
    Atom,
    Vector,
    Map,
    Keyword,
    String,
    Number,
    Bool,
    Nil
};

struct SourceLoc {
    std::string file;
    int line = 0;
    int col = 0;
};

struct SExpr {
    SExprType type;
    std::string value;
    std::vector<SExpr> children;
    SourceLoc loc;
};

enum class Capability : uint8_t {
    Terminal,
    Filesystem,
    Process,
    Network,
    HotReload
};

struct SourceMapping {
    std::string scl_file;
    int scl_line;
    int lua_line;
};

struct LuaChunk {
    std::string lua_source;
    std::vector<SourceMapping> source_map;
};

struct ProjectConfig {
    std::string name;
    std::string version;
    std::string entry_path;
    std::string test_dir;
};

struct MacroDef {
    std::string name;
    std::vector<std::string> params;
    SExpr body;
    std::string ns;
};

struct Namespace {
    std::string name;
    std::unordered_map<std::string, SExpr> definitions;
    std::unordered_map<std::string, std::string> docstrings;
    std::vector<std::string> required_modules;
};

enum class TestStatus : uint8_t {
    Pass,
    Fail,
    Error
};

struct TestCase {
    std::string name;
    std::string ns;
    SExpr body;
};

struct TestResult {
    std::string test_name;
    TestStatus status;
    int assertion_count = 0;
    std::string failure_message;
};

struct TestSuiteResult {
    int total = 0;
    int passed = 0;
    int failed = 0;
    int assertion_count = 0;
    std::vector<TestResult> results;
};

inline const char* sexpr_type_name(SExprType t) {
    switch (t) {
        case SExprType::List:    return "List";
        case SExprType::Atom:    return "Atom";
        case SExprType::Vector:  return "Vector";
        case SExprType::Map:     return "Map";
        case SExprType::Keyword: return "Keyword";
        case SExprType::String:  return "String";
        case SExprType::Number:  return "Number";
        case SExprType::Bool:    return "Bool";
        case SExprType::Nil:     return "Nil";
    }
    return "Unknown";
}

inline SExpr make_list(std::vector<SExpr> children, SourceLoc loc = {}) {
    return SExpr{SExprType::List, "", std::move(children), std::move(loc)};
}

inline SExpr make_atom(const std::string& val, SourceLoc loc = {}) {
    return SExpr{SExprType::Atom, val, {}, std::move(loc)};
}

inline SExpr make_string(const std::string& val, SourceLoc loc = {}) {
    return SExpr{SExprType::String, val, {}, std::move(loc)};
}

inline SExpr make_number(const std::string& val, SourceLoc loc = {}) {
    return SExpr{SExprType::Number, val, {}, std::move(loc)};
}

inline SExpr make_keyword(const std::string& val, SourceLoc loc = {}) {
    return SExpr{SExprType::Keyword, val, {}, std::move(loc)};
}

inline SExpr make_bool(bool val, SourceLoc loc = {}) {
    return SExpr{SExprType::Bool, val ? "true" : "false", {}, std::move(loc)};
}

inline SExpr make_nil(SourceLoc loc = {}) {
    return SExpr{SExprType::Nil, "nil", {}, std::move(loc)};
}

inline SExpr make_vector(std::vector<SExpr> children, SourceLoc loc = {}) {
    return SExpr{SExprType::Vector, "", std::move(children), std::move(loc)};
}

inline SExpr make_map(std::vector<SExpr> children, SourceLoc loc = {}) {
    return SExpr{SExprType::Map, "", std::move(children), std::move(loc)};
}

} // namespace scl
