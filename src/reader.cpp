#include "reader.h"
#include <cstdio>
#include <cstring>
#include <string>

namespace scl {

/// Internal parser state: tracks position, line, and column.
struct ReaderState {
    const std::string& source;
    size_t pos;
    std::string file_path;
    int line;
    int col;
};

static char peek(const ReaderState& s) {
    if (s.pos >= s.source.size()) return '\0';
    return s.source[s.pos];
}

/// Consume and return the current character, advancing line/col tracking.
static char advance(ReaderState& s) {
    char ch = s.source[s.pos];
    s.pos++;
    if (ch == '\n') { s.line++; s.col = 1; }
    else            { s.col++; }
    return ch;
}

static bool at_end(const ReaderState& s) {
    return s.pos >= s.source.size();
}

static SourceLoc make_loc(const ReaderState& s) {
    return SourceLoc{s.file_path, s.line, s.col};
}

/// Format an error string with file:line:col prefix.
static std::string reader_error(const ReaderState& s, const char* msg) {
    char buf[512];
    std::snprintf(buf, sizeof(buf), "%s:%d:%d: %s",
                  s.file_path.c_str(), s.line, s.col, msg);
    return std::string(buf);
}

/// True if ch is a separator (whitespace, comma, delimiter, or end-of-input).
static bool is_separator(char ch) {
    return ch == ' '  || ch == '\t' || ch == '\n' || ch == '\r'
        || ch == ','  || ch == '('  || ch == ')'
        || ch == '['  || ch == ']'  || ch == '{'  || ch == '}'
        || ch == '"'  || ch == ';'  || ch == '\0';
}

/// True if the string looks like a number (integer or float).
static bool is_number(const std::string& s) {
    if (s.empty()) return false;
    size_t i = 0;
    if (s[0] == '-' || s[0] == '+') {
        i = 1;
        if (i >= s.size()) return false;
    }
    bool has_dot = false;
    bool has_digit = false;
    for (; i < s.size(); i++) {
        if (s[i] == '.') {
            if (has_dot) return false;
            has_dot = true;
        } else if (s[i] >= '0' && s[i] <= '9') {
            has_digit = true;
        } else {
            return false;
        }
    }
    return has_digit;
}

/// If the source starts with #!, skip that first line.
static void skip_shebang(ReaderState& s) {
    if (s.pos != 0) return;
    if (s.source.size() < 2) return;
    if (s.source[0] != '#' || s.source[1] != '!') return;
    while (!at_end(s) && peek(s) != '\n') advance(s);
}

/// Skip whitespace, commas, and semicolon-delimited line comments.
static void skip_whitespace(ReaderState& s) {
    while (!at_end(s)) {
        char ch = peek(s);
        if (ch == ';') {
            while (!at_end(s) && peek(s) != '\n') advance(s);
        } else if (ch == ' ' || ch == '\t' || ch == '\r'
                || ch == '\n' || ch == ',') {
            advance(s);
        } else {
            return;
        }
    }
}

struct FormResult {
    SExpr expr;
    std::string error;
};

static FormResult read_form(ReaderState& s);

/// Parse a double-quoted string literal with escape processing.
static FormResult read_string(ReaderState& s) {
    auto loc = make_loc(s);
    advance(s); // consume opening "
    std::string buf;
    while (!at_end(s) && peek(s) != '"') {
        char ch = advance(s);
        if (ch == '\\') {
            if (at_end(s))
                return {{}, reader_error(s, "unterminated escape in string")};
            char esc = advance(s);
            switch (esc) {
                case 'n':  buf += '\n'; break;
                case 't':  buf += '\t'; break;
                case '\\': buf += '\\'; break;
                case '"':  buf += '"';  break;
                default: {
                    char msg[64];
                    std::snprintf(msg, sizeof(msg), "unknown escape: \\%c", esc);
                    return {{}, reader_error(s, msg)};
                }
            }
        } else {
            buf += ch;
        }
    }
    if (at_end(s))
        return {{}, reader_error(s, "unterminated string literal")};
    advance(s); // consume closing "
    return {make_string(buf, loc), {}};
}

/// Parse a keyword (leading colon already peeked).
static FormResult read_keyword(ReaderState& s) {
    auto loc = make_loc(s);
    advance(s); // consume ':'
    std::string buf;
    while (!at_end(s) && !is_separator(peek(s))) buf += advance(s);
    if (buf.empty()) return {{}, reader_error(s, "empty keyword")};
    return {make_keyword(buf, loc), {}};
}

/// Parse an atom (symbol, number, bool, or nil).
static FormResult read_atom(ReaderState& s) {
    auto loc = make_loc(s);
    std::string buf;
    while (!at_end(s) && !is_separator(peek(s))) buf += advance(s);
    if (buf == "true")  return {make_bool(true, loc), {}};
    if (buf == "false") return {make_bool(false, loc), {}};
    if (buf == "nil")   return {make_nil(loc), {}};
    if (is_number(buf)) return {make_number(buf, loc), {}};
    return {make_atom(buf, loc), {}};
}

/// Parse a collection delimited by close_ch. Shared by list, vector, and map.
static FormResult read_collection(ReaderState& s, char close_ch, SExprType type,
                                  const char* type_name) {
    auto loc = make_loc(s);
    advance(s); // consume opening delimiter
    std::vector<SExpr> items;
    while (true) {
        skip_whitespace(s);
        if (at_end(s)) {
            char msg[64];
            std::snprintf(msg, sizeof(msg), "unterminated %s, expected '%c'",
                          type_name, close_ch);
            return {{}, reader_error(s, msg)};
        }
        if (peek(s) == close_ch) { advance(s); break; }
        auto r = read_form(s);
        if (!r.error.empty()) return r;
        items.push_back(std::move(r.expr));
    }
    if (type == SExprType::Map && items.size() % 2 != 0)
        return {{}, reader_error(s, "map literal requires even number of forms")};
    switch (type) {
        case SExprType::List:   return {make_list(std::move(items), loc), {}};
        case SExprType::Vector: return {make_vector(std::move(items), loc), {}};
        case SExprType::Map:    return {make_map(std::move(items), loc), {}};
        default:                return {{}, reader_error(s, "internal: bad collection type")};
    }
}

/// Parse 'form  ->  (quote form).
static FormResult read_quote(ReaderState& s) {
    auto loc = make_loc(s);
    advance(s); // consume '
    skip_whitespace(s);
    if (at_end(s))
        return {{}, reader_error(s, "unexpected end of input after quote")};
    auto inner = read_form(s);
    if (!inner.error.empty()) return inner;
    std::vector<SExpr> children;
    children.push_back(make_atom("quote", loc));
    children.push_back(std::move(inner.expr));
    return {make_list(std::move(children), loc), {}};
}

/// Dispatch to the appropriate reader based on the next character.
static FormResult read_form(ReaderState& s) {
    skip_whitespace(s);
    if (at_end(s))
        return {{}, reader_error(s, "unexpected end of input")};
    char ch = peek(s);
    if (ch == '(')  return read_collection(s, ')', SExprType::List, "list");
    if (ch == '[')  return read_collection(s, ']', SExprType::Vector, "vector");
    if (ch == '{')  return read_collection(s, '}', SExprType::Map, "map");
    if (ch == '"')  return read_string(s);
    if (ch == '\'') return read_quote(s);
    if (ch == ':')  return read_keyword(s);
    if (ch == ')' || ch == ']' || ch == '}') {
        char msg[64];
        std::snprintf(msg, sizeof(msg), "unexpected '%c'", ch);
        return {{}, reader_error(s, msg)};
    }
    return read_atom(s);
}

ReadResult read_all(const std::string& source, const std::string& file_path) {
    ReaderState s{source, 0, file_path, 1, 1};
    skip_shebang(s);
    ReadResult result;
    while (true) {
        skip_whitespace(s);
        if (at_end(s)) break;
        auto r = read_form(s);
        if (!r.error.empty()) {
            result.error = std::move(r.error);
            return result;
        }
        result.forms.push_back(std::move(r.expr));
    }
    return result;
}

} // namespace scl
