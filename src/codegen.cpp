#include "codegen.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace scl {

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------

/// Number of spaces per indentation level in emitted Lua.
static constexpr int INDENT_WIDTH = 2;

/// Mangle a Clojure-style identifier into a valid Lua identifier.
/// `?` → `_QMARK_`, `!` → `_BANG_`, `-` → `_`.
static std::string mangle(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        switch (c) {
            case '?': out += "_QMARK_"; break;
            case '!': out += "_BANG_"; break;
            case '-': out += '_'; break;
            default:  out += c; break;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Internal state
// ---------------------------------------------------------------------------

/// Accumulates emitted Lua lines, source map entries, and compilation context.
struct CodegenState {
    std::vector<std::string> lines;
    std::vector<SourceMapping> source_map;
    int indent = 0;
    int lua_line = 1;
    bool has_ns = false;
    std::string ns_name;
    std::string file_path;
    /// Maps require alias (e.g. "b") to module name (e.g. "bar").
    std::unordered_map<std::string, std::string> aliases;
    /// Names defined in current namespace via def/defn (for M["name"] lookup).
    std::unordered_map<std::string, bool> ns_defs;
};

// ---------------------------------------------------------------------------
// Forward declarations
// ---------------------------------------------------------------------------

static std::string emit_expr(CodegenState& s, const SExpr& expr);
static void emit_statement(CodegenState& s, const SExpr& expr);
static void emit_tail(CodegenState& s, const SExpr& expr);
static void emit_body(CodegenState& s, const std::vector<SExpr>& children,
                      size_t start);
static void emit_if_form(CodegenState& s, const SExpr& expr, bool tail);
static void emit_let_form(CodegenState& s, const SExpr& expr, bool tail);
static void emit_do_form(CodegenState& s, const SExpr& expr, bool tail);

// ---------------------------------------------------------------------------
// Utilities
// ---------------------------------------------------------------------------

/// Return a string of spaces for the given indentation level.
static std::string indent_str(int level) {
    return std::string(static_cast<size_t>(level * INDENT_WIDTH), ' ');
}

/// Escape a string for embedding in a Lua double-quoted literal.
static std::string escape_lua(const std::string& str) {
    std::string out;
    out.reserve(str.size());
    for (char ch : str) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n";  break;
            case '\t': out += "\\t";  break;
            case '\r': out += "\\r";  break;
            case '\0': out += "\\0";  break;
            default:   out += ch;     break;
        }
    }
    return out;
}

/// Return the Lua operator string for an SCL operator name, or nullptr.
static const char* lua_operator(const std::string& name) {
    if (name == "+")    return "+";
    if (name == "-")    return "-";
    if (name == "*")    return "*";
    if (name == "/")    return "/";
    if (name == "<")    return "<";
    if (name == ">")    return ">";
    if (name == "<=")   return "<=";
    if (name == ">=")   return ">=";
    if (name == "=")    return "==";
    if (name == "not=") return "~=";
    if (name == "mod")  return "%";
    if (name == "and")  return "and";
    if (name == "or")   return "or";
    if (name == "..")   return "..";
    if (name == "not")  return "not ";
    return nullptr;
}

/// Join vector children into a comma-separated parameter list.
static std::string join_params(const SExpr& params_vec) {
    std::string result;
    for (size_t i = 0; i < params_vec.children.size(); i++) {
        if (i > 0) result += ", ";
        result += mangle(params_vec.children[i].value);
    }
    return result;
}

/// Check if the first child of a list is an atom with the given name.
static bool is_head(const SExpr& expr, const char* name) {
    return expr.type == SExprType::List
        && !expr.children.empty()
        && expr.children[0].type == SExprType::Atom
        && expr.children[0].value == name;
}

// ---------------------------------------------------------------------------
// Line emission
// ---------------------------------------------------------------------------

/// Emit a line with indentation and source map comment.
static void emit_line(CodegenState& s, const std::string& text,
                      const SourceLoc& loc) {
    std::string line = indent_str(s.indent) + text;
    if (!loc.file.empty() && loc.line > 0) {
        line += " -- @scl:" + loc.file + ":" + std::to_string(loc.line);
        s.source_map.push_back({loc.file, loc.line, s.lua_line});
    }
    s.lines.push_back(line);
    s.lua_line++;
}

/// Emit a structural line (end, else, do, while) with no source map.
static void emit_raw(CodegenState& s, const std::string& text) {
    s.lines.push_back(indent_str(s.indent) + text);
    s.lua_line++;
}

// ---------------------------------------------------------------------------
// NS form
// ---------------------------------------------------------------------------

/// Emit (ns name (:require [mod :as alias] ...)).
/// Sets up module table and require aliases.
static void emit_ns(CodegenState& s, const SExpr& expr) {
    s.has_ns = true;
    s.ns_name = expr.children[1].value;
    emit_line(s, "local M = {}", expr.loc);

    for (size_t i = 2; i < expr.children.size(); i++) {
        const auto& clause = expr.children[i];
        if (clause.type != SExprType::List) continue;
        if (clause.children.empty()) continue;
        if (clause.children[0].type != SExprType::Keyword) continue;
        if (clause.children[0].value != "require") continue;

        for (size_t j = 1; j < clause.children.size(); j++) {
            const auto& req = clause.children[j];
            if (req.type != SExprType::Vector) continue;
            if (req.children.size() < 3) continue;
            const auto& mod_name = req.children[0].value;
            const auto& alias = req.children[2].value;
            s.aliases[alias] = mod_name;
            emit_line(s, "local _" + alias + " = require(\"" + mod_name
                      + "\")", req.loc);
        }
    }
}

// ---------------------------------------------------------------------------
// Def form
// ---------------------------------------------------------------------------

/// Emit (def name value).
static void emit_def(CodegenState& s, const SExpr& expr) {
    const auto& name = expr.children[1].value;
    std::string prefix = s.has_ns ? "M[\"" + name + "\"]" : mangle(name);
    if (s.has_ns) s.ns_defs[name] = true;
    std::string val = (expr.children.size() > 2)
                          ? emit_expr(s, expr.children[2])
                          : "nil";
    emit_line(s, prefix + " = " + val, expr.loc);
}

// ---------------------------------------------------------------------------
// Defn form
// ---------------------------------------------------------------------------

/// Emit a single-arity defn: (defn name [args] body...).
static void emit_defn_single(CodegenState& s, const SExpr& expr) {
    const auto& name = expr.children[1].value;
    const auto& params = expr.children[2];
    std::string args = join_params(params);
    std::string prefix = s.has_ns ? "M[\"" + name + "\"]" : mangle(name);
    if (s.has_ns) s.ns_defs[name] = true;

    emit_line(s, prefix + " = function(" + args + ")", expr.loc);
    s.indent++;
    emit_body(s, expr.children, 3);
    s.indent--;
    emit_raw(s, "end");
}

/// Emit a multi-arity defn dispatching on select('#', ...).
static void emit_defn_multi(CodegenState& s, const SExpr& expr) {
    const auto& name = expr.children[1].value;
    std::string prefix = s.has_ns ? "M[\"" + name + "\"]" : mangle(name);
    if (s.has_ns) s.ns_defs[name] = true;

    emit_line(s, prefix + " = function(...)", expr.loc);
    s.indent++;
    emit_raw(s, "local _n = select('#', ...)");

    bool first = true;
    for (size_t i = 2; i < expr.children.size(); i++) {
        const auto& arity = expr.children[i];
        const auto& params = arity.children[0];
        size_t n_params = params.children.size();

        std::string kw = first ? "if" : "elseif";
        emit_raw(s, kw + " _n == " + std::to_string(n_params) + " then");
        s.indent++;
        emit_raw(s, "local " + join_params(params) + " = ...");
        emit_body(s, arity.children, 1);
        s.indent--;
        first = false;
    }

    emit_raw(s, "end");
    s.indent--;
    emit_raw(s, "end");
}

// ---------------------------------------------------------------------------
// If form
// ---------------------------------------------------------------------------

/// Emit (if test then else).
/// When tail is true, branches emit return; otherwise plain statements.
static void emit_if_form(CodegenState& s, const SExpr& expr, bool tail) {
    emit_line(s, "if " + emit_expr(s, expr.children[1]) + " then", expr.loc);
    s.indent++;
    if (tail) emit_tail(s, expr.children[2]);
    else      emit_statement(s, expr.children[2]);
    s.indent--;
    if (expr.children.size() > 3) {
        emit_raw(s, "else");
        s.indent++;
        if (tail) emit_tail(s, expr.children[3]);
        else      emit_statement(s, expr.children[3]);
        s.indent--;
    }
    emit_raw(s, "end");
}

// ---------------------------------------------------------------------------
// Let form
// ---------------------------------------------------------------------------

/// Emit (let [x 1 y 2] body...).
/// Wraps bindings in a do...end block.
static void emit_let_form(CodegenState& s, const SExpr& expr, bool tail) {
    emit_raw(s, "do");
    s.indent++;

    const auto& bindings = expr.children[1];
    for (size_t i = 0; i + 1 < bindings.children.size(); i += 2) {
        std::string name = mangle(bindings.children[i].value);
        std::string val = emit_expr(s, bindings.children[i + 1]);
        emit_line(s, "local " + name + " = " + val,
                  bindings.children[i].loc);
    }

    if (tail) {
        emit_body(s, expr.children, 2);
    } else {
        for (size_t i = 2; i < expr.children.size(); i++) {
            emit_statement(s, expr.children[i]);
        }
    }

    s.indent--;
    emit_raw(s, "end");
}

// ---------------------------------------------------------------------------
// Do form
// ---------------------------------------------------------------------------

/// Emit (do expr1 expr2 ...).
static void emit_do_form(CodegenState& s, const SExpr& expr, bool tail) {
    emit_raw(s, "do");
    s.indent++;
    if (tail) {
        emit_body(s, expr.children, 1);
    } else {
        for (size_t i = 1; i < expr.children.size(); i++) {
            emit_statement(s, expr.children[i]);
        }
    }
    s.indent--;
    emit_raw(s, "end");
}

// ---------------------------------------------------------------------------
// Try/catch form
// ---------------------------------------------------------------------------

/// Emit (try body... (catch e handler...)).
static void emit_try(CodegenState& s, const SExpr& expr) {
    size_t catch_idx = expr.children.size();
    for (size_t i = 1; i < expr.children.size(); i++) {
        if (is_head(expr.children[i], "catch")) {
            catch_idx = i;
            break;
        }
    }

    emit_line(s, "local _ok, _err = pcall(function()", expr.loc);
    s.indent++;
    for (size_t i = 1; i < catch_idx; i++) {
        if (i == catch_idx - 1) {
            emit_tail(s, expr.children[i]);
        } else {
            emit_statement(s, expr.children[i]);
        }
    }
    s.indent--;
    emit_raw(s, "end)");

    if (catch_idx < expr.children.size()) {
        const auto& cc = expr.children[catch_idx];
        const auto& err_name = cc.children[1].value;
        emit_raw(s, "if not _ok then");
        s.indent++;
        emit_raw(s, "local " + err_name + " = _err");
        for (size_t i = 2; i < cc.children.size(); i++) {
            emit_statement(s, cc.children[i]);
        }
        s.indent--;
        emit_raw(s, "end");
    }
}

// ---------------------------------------------------------------------------
// Loop/recur form
// ---------------------------------------------------------------------------

/// Emit (loop [x init] body... (recur new_x)).
static void emit_loop(CodegenState& s, const SExpr& expr) {
    const auto& bindings = expr.children[1];

    for (size_t i = 0; i + 1 < bindings.children.size(); i += 2) {
        std::string name = mangle(bindings.children[i].value);
        std::string val = emit_expr(s, bindings.children[i + 1]);
        emit_line(s, "local " + name + " = " + val, expr.loc);
    }

    emit_raw(s, "while true do");
    s.indent++;

    for (size_t i = 2; i < expr.children.size(); i++) {
        const auto& child = expr.children[i];
        if (is_head(child, "recur")) {
            size_t n_vars = bindings.children.size() / 2;
            for (size_t j = 0; j < n_vars; j++) {
                std::string name = mangle(bindings.children[j * 2].value);
                std::string val = emit_expr(s, child.children[j + 1]);
                emit_line(s, name + " = " + val, child.loc);
            }
        } else {
            emit_statement(s, child);
        }
    }

    s.indent--;
    emit_raw(s, "end");
}

// ---------------------------------------------------------------------------
// Lua interop form
// ---------------------------------------------------------------------------

/// Emit (lua "code") -- insert raw Lua verbatim.
static void emit_lua_interop(CodegenState& s, const SExpr& expr) {
    if (expr.children.size() > 1
        && expr.children[1].type == SExprType::String) {
        emit_line(s, expr.children[1].value, expr.loc);
    }
}

// ---------------------------------------------------------------------------
// Expression helpers
// ---------------------------------------------------------------------------

/// Emit an atom, translating qualified names (alias/fn) to table lookups.
static std::string emit_atom_expr(CodegenState& s, const SExpr& expr) {
    const auto& val = expr.value;
    auto slash = val.find('/');
    if (slash != std::string::npos) {
        std::string prefix = val.substr(0, slash);
        std::string suffix = val.substr(slash + 1);
        auto it = s.aliases.find(prefix);
        if (it != s.aliases.end()) {
            return "_" + prefix + "[\"" + mangle(suffix) + "\"]";
        }
    }
    if (s.has_ns && s.ns_defs.count(val)) {
        return "M[\"" + val + "\"]";
    }
    return mangle(val);
}

/// Emit a vector literal: [1 2 3] -> {1, 2, 3}.
static std::string emit_vector_expr(CodegenState& s, const SExpr& expr) {
    std::string result = "{";
    for (size_t i = 0; i < expr.children.size(); i++) {
        if (i > 0) result += ", ";
        result += emit_expr(s, expr.children[i]);
    }
    result += "}";
    return result;
}

/// Emit a map literal: {:a 1 :b 2} -> {["a"] = 1, ["b"] = 2}.
static std::string emit_map_expr(CodegenState& s, const SExpr& expr) {
    std::string result = "{";
    for (size_t i = 0; i + 1 < expr.children.size(); i += 2) {
        if (i > 0) result += ", ";
        result += "[" + emit_expr(s, expr.children[i]) + "] = "
                + emit_expr(s, expr.children[i + 1]);
    }
    result += "}";
    return result;
}

/// Emit an anonymous function expression: (fn [x] body) -> function(x) ... end.
static std::string emit_fn_expr(CodegenState& s, const SExpr& expr) {
    const auto& params = expr.children[1];
    std::string args = join_params(params);

    if (expr.children.size() == 3) {
        return "function(" + args + ") return "
             + emit_expr(s, expr.children[2]) + " end";
    }

    std::string body;
    for (size_t i = 2; i < expr.children.size(); i++) {
        if (!body.empty()) body += " ";
        if (i == expr.children.size() - 1) {
            body += "return " + emit_expr(s, expr.children[i]);
        } else {
            body += emit_expr(s, expr.children[i]) + ";";
        }
    }
    return "function(" + args + ") " + body + " end";
}

/// Emit an infix operator expression: (+ 1 2) -> (1 + 2).
static std::string emit_operator_expr(CodegenState& s, const SExpr& expr,
                                      const char* op) {
    size_t argc = expr.children.size() - 1;

    if (argc == 1) {
        return "(" + std::string(op) + emit_expr(s, expr.children[1]) + ")";
    }
    if (argc == 2) {
        return "(" + emit_expr(s, expr.children[1]) + " " + op + " "
             + emit_expr(s, expr.children[2]) + ")";
    }
    // N-ary: fold left
    std::string result = emit_expr(s, expr.children[1]);
    for (size_t i = 2; i < expr.children.size(); i++) {
        result = "(" + result + " " + op + " "
               + emit_expr(s, expr.children[i]) + ")";
    }
    return result;
}

/// Emit a regular function call: (f a b) -> f(a, b).
static std::string emit_call_expr(CodegenState& s, const SExpr& expr) {
    std::string fn = emit_expr(s, expr.children[0]);
    std::string args;
    for (size_t i = 1; i < expr.children.size(); i++) {
        if (i > 1) args += ", ";
        args += emit_expr(s, expr.children[i]);
    }
    return fn + "(" + args + ")";
}

/// Dispatch list expression to operator, fn, or function call.
static std::string emit_list_expr(CodegenState& s, const SExpr& expr) {
    if (expr.children.empty()) return "nil";

    const auto& head = expr.children[0];
    if (head.type == SExprType::Atom) {
        const char* op = lua_operator(head.value);
        if (op) return emit_operator_expr(s, expr, op);
        if (head.value == "fn") return emit_fn_expr(s, expr);
    }
    return emit_call_expr(s, expr);
}

// ---------------------------------------------------------------------------
// Core emission functions
// ---------------------------------------------------------------------------

/// Convert an SExpr to an inline Lua expression string.
static std::string emit_expr(CodegenState& s, const SExpr& expr) {
    switch (expr.type) {
        case SExprType::Number:  return expr.value;
        case SExprType::Bool:    return expr.value;
        case SExprType::Nil:     return "nil";
        case SExprType::String:  return "\"" + escape_lua(expr.value) + "\"";
        case SExprType::Keyword: return "\"" + expr.value + "\"";
        case SExprType::Atom:    return emit_atom_expr(s, expr);
        case SExprType::Vector:  return emit_vector_expr(s, expr);
        case SExprType::Map:     return emit_map_expr(s, expr);
        case SExprType::List:    return emit_list_expr(s, expr);
    }
    return "nil";
}

/// Emit a form in tail position (last expression in a body).
/// Propagates return into if/let/do branches.
static void emit_tail(CodegenState& s, const SExpr& expr) {
    if (expr.type == SExprType::List && !expr.children.empty()) {
        const auto& head = expr.children[0];
        if (head.type == SExprType::Atom) {
            if (head.value == "if") {
                emit_if_form(s, expr, true);
                return;
            }
            if (head.value == "let") {
                emit_let_form(s, expr, true);
                return;
            }
            if (head.value == "do") {
                emit_do_form(s, expr, true);
                return;
            }
        }
    }
    emit_line(s, "return " + emit_expr(s, expr), expr.loc);
}

/// Emit a function body: all but last as statements, last in tail position.
static void emit_body(CodegenState& s, const std::vector<SExpr>& children,
                      size_t start) {
    if (start >= children.size()) return;
    size_t last = children.size() - 1;
    for (size_t i = start; i < last; i++) {
        emit_statement(s, children[i]);
    }
    emit_tail(s, children[last]);
}

/// Emit a top-level or block-level statement.
static void emit_statement(CodegenState& s, const SExpr& expr) {
    if (expr.type != SExprType::List) {
        emit_line(s, emit_expr(s, expr), expr.loc);
        return;
    }
    if (expr.children.empty()) return;

    const auto& head = expr.children[0];
    if (head.type == SExprType::Atom) {
        if (head.value == "ns")   { emit_ns(s, expr);                return; }
        if (head.value == "def")  { emit_def(s, expr);               return; }
        if (head.value == "defn") {
            if (expr.children.size() > 2
                && expr.children[2].type == SExprType::List) {
                emit_defn_multi(s, expr);
            } else {
                emit_defn_single(s, expr);
            }
            return;
        }
        if (head.value == "if")   { emit_if_form(s, expr, false);    return; }
        if (head.value == "let")  { emit_let_form(s, expr, false);   return; }
        if (head.value == "do")   { emit_do_form(s, expr, false);    return; }
        if (head.value == "try")  { emit_try(s, expr);               return; }
        if (head.value == "loop") { emit_loop(s, expr);              return; }
        if (head.value == "lua")  { emit_lua_interop(s, expr);       return; }
    }

    // Default: expression as statement (function calls, etc.)
    emit_line(s, emit_expr(s, expr), expr.loc);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

LuaChunk generate(const std::vector<SExpr>& forms,
                  const std::string& file_path) {
    CodegenState s;
    s.file_path = file_path;

    for (const auto& form : forms) {
        emit_statement(s, form);
    }

    if (s.has_ns) {
        emit_raw(s, "return M");
    }

    LuaChunk chunk;
    for (const auto& line : s.lines) {
        chunk.lua_source += line + "\n";
    }
    chunk.source_map = std::move(s.source_map);
    return chunk;
}

} // namespace scl
