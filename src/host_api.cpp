/// @file host_api.cpp
/// @brief Full implementation of all SCL host API modules.

#include "host_api.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/wait.h>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace scl {

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------

static constexpr const char* CAP_KW_TERMINAL   = ":terminal";
static constexpr const char* CAP_KW_FILESYSTEM = ":filesystem";
static constexpr const char* CAP_KW_PROCESS    = ":process";
static constexpr const char* CAP_KW_NETWORK    = ":network";
static constexpr const char* CAP_KW_HOTRELOAD  = ":hotreload";

static constexpr int READ_LINE_BUF_SIZE = 4096;

/// Portable memmem: find needle in haystack. Returns pointer or nullptr.
static const char* find_substr(const char* haystack, size_t haystack_len,
                               const char* needle, size_t needle_len) {
    if (needle_len == 0) return haystack;
    if (needle_len > haystack_len) return nullptr;
    size_t limit = haystack_len - needle_len;
    for (size_t i = 0; i <= limit; i++) {
        if (std::memcmp(haystack + i, needle, needle_len) == 0)
            return haystack + i;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Capability helpers (public)
// ---------------------------------------------------------------------------

const char* capability_keyword(Capability cap) {
    switch (cap) {
        case Capability::Terminal:   return CAP_KW_TERMINAL;
        case Capability::Filesystem: return CAP_KW_FILESYSTEM;
        case Capability::Process:    return CAP_KW_PROCESS;
        case Capability::Network:    return CAP_KW_NETWORK;
        case Capability::HotReload:  return CAP_KW_HOTRELOAD;
    }
    return ":unknown";
}

static bool has_capability(const std::vector<Capability>& caps, Capability cap) {
    for (auto c : caps) { if (c == cap) return true; }
    return false;
}

const std::vector<Capability>* host_get_caps(lua_State* L) {
    return static_cast<const std::vector<Capability>*>(
        lua_touserdata(L, lua_upvalueindex(1)));
}

void host_gate(lua_State* L, Capability required, const char* fn_name) {
    const auto* caps = host_get_caps(L);
    if (!has_capability(*caps, required))
        luaL_error(L, "%s requires %s capability", fn_name,
                   capability_keyword(required));
}

// ---------------------------------------------------------------------------
// File I/O helpers (shared by scl.io and scl.fs)
// ---------------------------------------------------------------------------

/// Read an entire file into a std::string. Returns false on failure.
static bool read_file_to_string(const char* path, std::string& out) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz < 0) { std::fclose(f); return false; }
    out.resize(static_cast<size_t>(sz));
    size_t rd = std::fread(&out[0], 1, static_cast<size_t>(sz), f);
    std::fclose(f);
    out.resize(rd);
    return true;
}

/// Write a string to a file. Returns false on failure.
static bool write_string_to_file(const char* path, const char* data,
                                 size_t len) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    size_t written = std::fwrite(data, 1, len, f);
    std::fclose(f);
    return written == len;
}

// ---------------------------------------------------------------------------
// scl.io callbacks
// ---------------------------------------------------------------------------

static int io_println(lua_State* L) {
    luaL_tolstring(L, 1, nullptr);
    std::printf("%s\n", lua_tostring(L, -1));
    lua_pop(L, 1);
    return 0;
}

static int io_print(lua_State* L) {
    luaL_tolstring(L, 1, nullptr);
    std::printf("%s", lua_tostring(L, -1));
    lua_pop(L, 1);
    return 0;
}

static int io_read_line(lua_State* L) {
    char buf[READ_LINE_BUF_SIZE];
    if (!std::fgets(buf, READ_LINE_BUF_SIZE, stdin)) {
        lua_pushnil(L);
        return 1;
    }
    // Strip trailing newline.
    size_t len = std::strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        buf[len - 1] = '\0';
        len--;
    }
    if (len > 0 && buf[len - 1] == '\r') {
        buf[len - 1] = '\0';
    }
    lua_pushstring(L, buf);
    return 1;
}

static int io_slurp(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.io/slurp");
    const char* path = luaL_checkstring(L, 1);
    std::string contents;
    if (!read_file_to_string(path, contents))
        return luaL_error(L, "scl.io/slurp: cannot read file '%s'", path);
    lua_pushlstring(L, contents.data(), contents.size());
    return 1;
}

static int io_spit(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.io/spit");
    const char* path = luaL_checkstring(L, 1);
    size_t len = 0;
    const char* data = luaL_checklstring(L, 2, &len);
    if (!write_string_to_file(path, data, len))
        return luaL_error(L, "scl.io/spit: cannot write file '%s'", path);
    return 0;
}

static const luaL_Reg io_funcs[] = {
    {"println",   io_println},
    {"print",     io_print},
    {"read_line", io_read_line},
    {"slurp",     io_slurp},
    {"spit",      io_spit},
    {nullptr,     nullptr}
};

// ---------------------------------------------------------------------------
// scl.str callbacks
// ---------------------------------------------------------------------------

/// Simple `{}` placeholder replacement.
static int str_format(lua_State* L) {
    size_t fmt_len = 0;
    const char* fmt = luaL_checklstring(L, 1, &fmt_len);
    int nargs = lua_gettop(L);
    int arg_idx = 2;
    std::string result;
    result.reserve(fmt_len);

    for (size_t i = 0; i < fmt_len; i++) {
        if (fmt[i] == '{' && i + 1 < fmt_len && fmt[i + 1] == '}') {
            if (arg_idx <= nargs) {
                size_t vlen = 0;
                const char* val = luaL_tolstring(L, arg_idx, &vlen);
                result.append(val, vlen);
                lua_pop(L, 1); // pop tostring result
                arg_idx++;
            } else {
                result.append("{}");
            }
            i++; // skip '}'
        } else {
            result.push_back(fmt[i]);
        }
    }
    lua_pushlstring(L, result.data(), result.size());
    return 1;
}

/// Split string by separator into a Lua array table.
static int str_split(lua_State* L) {
    size_t str_len = 0;
    const char* str = luaL_checklstring(L, 1, &str_len);
    size_t sep_len = 0;
    const char* sep = luaL_checklstring(L, 2, &sep_len);

    lua_newtable(L);
    int idx = 1;

    if (sep_len == 0) {
        // Empty separator: split into individual characters.
        for (size_t i = 0; i < str_len; i++) {
            lua_pushlstring(L, str + i, 1);
            lua_rawseti(L, -2, idx++);
        }
        return 1;
    }

    const char* start = str;
    const char* end = str + str_len;
    while (start <= end) {
        const char* found = find_substr(
            start, static_cast<size_t>(end - start), sep, sep_len);
        if (!found) {
            lua_pushlstring(L, start, static_cast<size_t>(end - start));
            lua_rawseti(L, -2, idx);
            break;
        }
        lua_pushlstring(L, start, static_cast<size_t>(found - start));
        lua_rawseti(L, -2, idx++);
        start = found + sep_len;
    }
    return 1;
}

/// Join a Lua array with a separator.
static int str_join(lua_State* L) {
    size_t sep_len = 0;
    const char* sep = luaL_checklstring(L, 1, &sep_len);
    luaL_checktype(L, 2, LUA_TTABLE);

    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 2));
    std::string result;

    for (lua_Integer i = 1; i <= n; i++) {
        if (i > 1) result.append(sep, sep_len);
        lua_rawgeti(L, 2, i);
        size_t vlen = 0;
        const char* val = luaL_tolstring(L, -1, &vlen);
        result.append(val, vlen);
        lua_pop(L, 2); // pop rawgeti value + tostring result
    }
    lua_pushlstring(L, result.data(), result.size());
    return 1;
}

/// Trim leading and trailing whitespace.
static int str_trim(lua_State* L) {
    size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);

    size_t start = 0;
    while (start < len && std::isspace(static_cast<unsigned char>(s[start])))
        start++;

    size_t end = len;
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
        end--;

    lua_pushlstring(L, s + start, end - start);
    return 1;
}

static int str_starts_with(lua_State* L) {
    size_t slen = 0, plen = 0;
    const char* s = luaL_checklstring(L, 1, &slen);
    const char* prefix = luaL_checklstring(L, 2, &plen);
    lua_pushboolean(L, slen >= plen && std::memcmp(s, prefix, plen) == 0);
    return 1;
}

static int str_ends_with(lua_State* L) {
    size_t slen = 0, plen = 0;
    const char* s = luaL_checklstring(L, 1, &slen);
    const char* suffix = luaL_checklstring(L, 2, &plen);
    lua_pushboolean(L, slen >= plen &&
                    std::memcmp(s + slen - plen, suffix, plen) == 0);
    return 1;
}

/// Replace all occurrences of target with replacement.
static int str_replace(lua_State* L) {
    size_t slen = 0, tlen = 0, rlen = 0;
    const char* s = luaL_checklstring(L, 1, &slen);
    const char* target = luaL_checklstring(L, 2, &tlen);
    const char* replacement = luaL_checklstring(L, 3, &rlen);

    if (tlen == 0) {
        lua_pushlstring(L, s, slen);
        return 1;
    }

    std::string result;
    result.reserve(slen);
    const char* pos = s;
    const char* end = s + slen;
    while (pos < end) {
        const char* found = find_substr(
            pos, static_cast<size_t>(end - pos), target, tlen);
        if (!found) {
            result.append(pos, static_cast<size_t>(end - pos));
            break;
        }
        result.append(pos, static_cast<size_t>(found - pos));
        result.append(replacement, rlen);
        pos = found + tlen;
    }
    lua_pushlstring(L, result.data(), result.size());
    return 1;
}

static int str_upper(lua_State* L) {
    size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);
    std::string result(s, len);
    for (size_t i = 0; i < len; i++)
        result[i] = static_cast<char>(
            std::toupper(static_cast<unsigned char>(result[i])));
    lua_pushlstring(L, result.data(), result.size());
    return 1;
}

static int str_lower(lua_State* L) {
    size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);
    std::string result(s, len);
    for (size_t i = 0; i < len; i++)
        result[i] = static_cast<char>(
            std::tolower(static_cast<unsigned char>(result[i])));
    lua_pushlstring(L, result.data(), result.size());
    return 1;
}

static int str_length(lua_State* L) {
    size_t len = 0;
    luaL_checklstring(L, 1, &len);
    lua_pushinteger(L, static_cast<lua_Integer>(len));
    return 1;
}

static const luaL_Reg str_funcs[] = {
    {"format",             str_format},
    {"split",              str_split},
    {"join",               str_join},
    {"trim",               str_trim},
    {"starts_with_QMARK_", str_starts_with},
    {"ends_with_QMARK_",   str_ends_with},
    {"replace",            str_replace},
    {"upper",              str_upper},
    {"lower",              str_lower},
    {"length",             str_length},
    {nullptr,              nullptr}
};

// ---------------------------------------------------------------------------
// scl.math callbacks
// ---------------------------------------------------------------------------

static int math_abs(lua_State* L) {
    lua_pushnumber(L, std::fabs(luaL_checknumber(L, 1)));
    return 1;
}

static int math_min(lua_State* L) {
    double a = luaL_checknumber(L, 1);
    double b = luaL_checknumber(L, 2);
    lua_pushnumber(L, (a < b) ? a : b);
    return 1;
}

static int math_max(lua_State* L) {
    double a = luaL_checknumber(L, 1);
    double b = luaL_checknumber(L, 2);
    lua_pushnumber(L, (a > b) ? a : b);
    return 1;
}

static int math_floor(lua_State* L) {
    lua_pushnumber(L, std::floor(luaL_checknumber(L, 1)));
    return 1;
}

static int math_ceil(lua_State* L) {
    lua_pushnumber(L, std::ceil(luaL_checknumber(L, 1)));
    return 1;
}

static int math_round(lua_State* L) {
    lua_pushnumber(L, std::round(luaL_checknumber(L, 1)));
    return 1;
}

static int math_mod(lua_State* L) {
    double a = luaL_checknumber(L, 1);
    double b = luaL_checknumber(L, 2);
    lua_pushnumber(L, std::fmod(a, b));
    return 1;
}

static int math_pow(lua_State* L) {
    double a = luaL_checknumber(L, 1);
    double b = luaL_checknumber(L, 2);
    lua_pushnumber(L, std::pow(a, b));
    return 1;
}

static int math_sqrt(lua_State* L) {
    lua_pushnumber(L, std::sqrt(luaL_checknumber(L, 1)));
    return 1;
}

static const luaL_Reg math_funcs[] = {
    {"abs",   math_abs},
    {"min",   math_min},
    {"max",   math_max},
    {"floor", math_floor},
    {"ceil",  math_ceil},
    {"round", math_round},
    {"mod",   math_mod},
    {"pow",   math_pow},
    {"sqrt",  math_sqrt},
    {nullptr, nullptr}
};

// ---------------------------------------------------------------------------
// scl.coll callbacks
// ---------------------------------------------------------------------------

/// Copy all key/value pairs from the table at `src_idx` into a new table
/// pushed onto the stack.
static void copy_table(lua_State* L, int src_idx) {
    src_idx = lua_absindex(L, src_idx);
    lua_newtable(L);
    lua_pushnil(L);
    while (lua_next(L, src_idx) != 0) {
        lua_pushvalue(L, -2); // key
        lua_insert(L, -2);    // key value key -> key key value
        lua_rawset(L, -4);    // new_table[key] = value
    }
}

/// Apply function (at stack idx 1) to each element of array (at stack idx 2).
/// Push result table.
static int coll_map(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    luaL_checktype(L, 2, LUA_TTABLE);

    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 2));
    lua_newtable(L);
    for (lua_Integer i = 1; i <= n; i++) {
        lua_pushvalue(L, 1);  // function
        lua_rawgeti(L, 2, i); // element
        lua_call(L, 1, 1);
        lua_rawseti(L, -2, i);
    }
    return 1;
}

/// Keep elements where predicate returns truthy.
static int coll_filter(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    luaL_checktype(L, 2, LUA_TTABLE);

    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 2));
    lua_newtable(L);
    lua_Integer out_idx = 1;
    for (lua_Integer i = 1; i <= n; i++) {
        lua_pushvalue(L, 1);  // predicate
        lua_rawgeti(L, 2, i); // element
        lua_call(L, 1, 1);
        int keep = lua_toboolean(L, -1);
        lua_pop(L, 1);
        if (keep) {
            lua_rawgeti(L, 2, i);
            lua_rawseti(L, -2, out_idx++);
        }
    }
    return 1;
}

/// Fold left: reduce(f, init, table).
static int coll_reduce(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    // arg 2 = initial value (any type)
    luaL_checktype(L, 3, LUA_TTABLE);

    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 3));
    lua_pushvalue(L, 2); // accumulator on top of stack

    for (lua_Integer i = 1; i <= n; i++) {
        lua_pushvalue(L, 1);  // function
        lua_pushvalue(L, -2); // current accumulator
        lua_rawgeti(L, 3, i); // element
        lua_call(L, 2, 1);
        lua_remove(L, -2);    // remove old accumulator
    }
    return 1; // final accumulator is on top
}

/// Return first element of array (index 1), or nil.
static int coll_first(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_rawgeti(L, 1, 1);
    return 1;
}

/// Return new table with elements 2..n.
static int coll_rest(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 1));
    lua_newtable(L);
    for (lua_Integer i = 2; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        lua_rawseti(L, -2, i - 1);
    }
    return 1;
}

/// Return array length (rawlen).
static int coll_count(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushinteger(L, static_cast<lua_Integer>(lua_rawlen(L, 1)));
    return 1;
}

/// Append value to end of table copy.
static int coll_conj(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    copy_table(L, 1);
    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, -1));
    lua_pushvalue(L, 2);
    lua_rawseti(L, -2, n + 1);
    return 1;
}

/// Copy table, set key=value.
static int coll_assoc(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    copy_table(L, 1);
    lua_pushvalue(L, 2); // key
    lua_pushvalue(L, 3); // value
    lua_rawset(L, -3);
    return 1;
}

/// Get value at key (or nil).
static int coll_get(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushvalue(L, 2);
    lua_rawget(L, 1);
    return 1;
}

/// Return array of all keys.
static int coll_keys(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_newtable(L);
    lua_Integer idx = 1;
    lua_pushnil(L);
    while (lua_next(L, 1) != 0) {
        lua_pop(L, 1);           // pop value, keep key
        lua_pushvalue(L, -1);    // copy key (next needs original)
        lua_rawseti(L, -3, idx++);
    }
    return 1;
}

/// Return array of all values.
static int coll_vals(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_newtable(L);
    lua_Integer idx = 1;
    lua_pushnil(L);
    while (lua_next(L, 1) != 0) {
        lua_rawseti(L, -3, idx++); // pops value
    }
    return 1;
}

/// Shallow merge: table2 wins on conflicts.
static int coll_merge(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);
    copy_table(L, 1); // new table on top
    // Overlay table2 entries.
    lua_pushnil(L);
    while (lua_next(L, 2) != 0) {
        lua_pushvalue(L, -2); // key
        lua_insert(L, -2);    // key key value -> key key value
        lua_rawset(L, -4);    // new_table[key] = value
    }
    return 1;
}

/// Concatenate two arrays.
static int coll_concat(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);

    lua_Integer n1 = static_cast<lua_Integer>(lua_rawlen(L, 1));
    lua_Integer n2 = static_cast<lua_Integer>(lua_rawlen(L, 2));

    lua_newtable(L);
    for (lua_Integer i = 1; i <= n1; i++) {
        lua_rawgeti(L, 1, i);
        lua_rawseti(L, -2, i);
    }
    for (lua_Integer i = 1; i <= n2; i++) {
        lua_rawgeti(L, 2, i);
        lua_rawseti(L, -2, n1 + i);
    }
    return 1;
}

/// Return reversed copy of array.
static int coll_reverse(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 1));
    lua_newtable(L);
    for (lua_Integer i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        lua_rawseti(L, -2, n - i + 1);
    }
    return 1;
}

/// Sort: copy to new table, then bubble sort in-place using lua_compare.
static int coll_sort(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 1));

    // Copy to new table.
    lua_newtable(L);
    for (lua_Integer i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        lua_rawseti(L, -2, i);
    }

    int tbl = lua_gettop(L);
    for (lua_Integer i = 1; i < n; i++) {
        for (lua_Integer j = 1; j <= n - i; j++) {
            lua_rawgeti(L, tbl, j);     // stack: ... tbl j_val
            lua_rawgeti(L, tbl, j + 1); // stack: ... tbl j_val j1_val
            if (lua_compare(L, -1, -2, LUA_OPLT)) {
                // j1_val < j_val: swap them in the table.
                // stack top is j1_val (-1), j_val (-2).
                lua_rawseti(L, tbl, j);     // tbl[j] = j1_val (pops -1)
                lua_rawseti(L, tbl, j + 1); // tbl[j+1] = j_val (pops -1)
            } else {
                lua_pop(L, 2);
            }
        }
    }
    return 1;
}

/// True if table is empty (rawlen==0 and no next() key).
static int coll_empty(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_rawlen(L, 1) != 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushnil(L);
    int empty = (lua_next(L, 1) == 0);
    if (!empty) lua_pop(L, 2); // pop key+value
    lua_pushboolean(L, empty);
    return 1;
}

/// True if table contains the given key.
static int coll_contains(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushvalue(L, 2);
    lua_rawget(L, 1);
    lua_pushboolean(L, !lua_isnil(L, -1));
    lua_replace(L, -2); // replace rawget result with boolean
    return 1;
}

static const luaL_Reg coll_funcs[] = {
    {"map",              coll_map},
    {"filter",           coll_filter},
    {"reduce",           coll_reduce},
    {"first",            coll_first},
    {"rest",             coll_rest},
    {"count",            coll_count},
    {"conj",             coll_conj},
    {"assoc",            coll_assoc},
    {"get",              coll_get},
    {"keys",             coll_keys},
    {"vals",             coll_vals},
    {"merge",            coll_merge},
    {"concat",           coll_concat},
    {"reverse",          coll_reverse},
    {"sort",             coll_sort},
    {"empty_QMARK_",     coll_empty},
    {"contains_QMARK_",  coll_contains},
    {nullptr,            nullptr}
};

// ---------------------------------------------------------------------------
// scl.fs callbacks
// ---------------------------------------------------------------------------

static int fs_exists(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.fs/exists?");
    const char* path = luaL_checkstring(L, 1);
    struct stat st;
    lua_pushboolean(L, stat(path, &st) == 0);
    return 1;
}

static int fs_read_file(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.fs/read-file");
    const char* path = luaL_checkstring(L, 1);
    std::string contents;
    if (!read_file_to_string(path, contents))
        return luaL_error(L, "scl.fs/read-file: cannot read '%s'", path);
    lua_pushlstring(L, contents.data(), contents.size());
    return 1;
}

static int fs_write_file(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.fs/write-file");
    const char* path = luaL_checkstring(L, 1);
    size_t len = 0;
    const char* data = luaL_checklstring(L, 2, &len);
    if (!write_string_to_file(path, data, len))
        return luaL_error(L, "scl.fs/write-file: cannot write '%s'", path);
    return 0;
}

static int fs_list_dir(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.fs/list-dir");
    const char* path = luaL_checkstring(L, 1);
    DIR* dir = opendir(path);
    if (!dir)
        return luaL_error(L, "scl.fs/list-dir: cannot open '%s'", path);

    lua_newtable(L);
    lua_Integer idx = 1;
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        if (std::strcmp(entry->d_name, ".") == 0 ||
            std::strcmp(entry->d_name, "..") == 0)
            continue;
        lua_pushstring(L, entry->d_name);
        lua_rawseti(L, -2, idx++);
    }
    closedir(dir);
    return 1;
}

static int fs_mkdir(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.fs/mkdir");
    const char* path = luaL_checkstring(L, 1);
    static constexpr int DIR_PERMS = 0755;
    lua_pushboolean(L, mkdir(path, DIR_PERMS) == 0);
    return 1;
}

static int fs_rm(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.fs/rm");
    const char* path = luaL_checkstring(L, 1);
    lua_pushboolean(L, std::remove(path) == 0);
    return 1;
}

static int fs_stat(lua_State* L) {
    host_gate(L, Capability::Filesystem, "scl.fs/stat");
    const char* path = luaL_checkstring(L, 1);
    struct stat st;
    if (stat(path, &st) != 0)
        return luaL_error(L, "scl.fs/stat: cannot stat '%s'", path);

    lua_newtable(L);
    lua_pushinteger(L, static_cast<lua_Integer>(st.st_size));
    lua_setfield(L, -2, "size");
    lua_pushstring(L, S_ISDIR(st.st_mode) ? "directory" : "file");
    lua_setfield(L, -2, "type");
    return 1;
}

static const luaL_Reg fs_funcs[] = {
    {"exists_QMARK_", fs_exists},
    {"read_file",     fs_read_file},
    {"write_file",    fs_write_file},
    {"list_dir",      fs_list_dir},
    {"mkdir",         fs_mkdir},
    {"rm",            fs_rm},
    {"stat",          fs_stat},
    {nullptr,         nullptr}
};

// ---------------------------------------------------------------------------
// scl.os callbacks
// ---------------------------------------------------------------------------

static int os_exit(lua_State* L) {
    int code = static_cast<int>(luaL_optinteger(L, 1, 0));
    lua_getglobal(L, "_scl_real_exit");
    if (lua_isfunction(L, -1)) {
        lua_pushinteger(L, code);
        lua_call(L, 1, 0);
    }
    return 0;
}

static int os_args(lua_State* L) {
    lua_getglobal(L, "arg");
    if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_newtable(L); }
    return 1;
}

static int os_exec(lua_State* L) {
    host_gate(L, Capability::Process, "scl.os/exec");
    const char* cmd = luaL_checkstring(L, 1);
    FILE* proc = popen(cmd, "r");
    if (!proc)
        return luaL_error(L, "scl.os/exec: cannot execute '%s'", cmd);

    std::string output;
    static constexpr int EXEC_BUF_SIZE = 4096;
    char buf[EXEC_BUF_SIZE];
    while (std::fgets(buf, EXEC_BUF_SIZE, proc))
        output.append(buf);

    int status = pclose(proc);
    int exit_code = WEXITSTATUS(status);

    lua_pushlstring(L, output.data(), output.size());
    lua_pushinteger(L, exit_code);
    return 2;
}

static int os_env(lua_State* L) {
    host_gate(L, Capability::Process, "scl.os/env");
    const char* name = luaL_checkstring(L, 1);
    const char* val = std::getenv(name);
    if (val)
        lua_pushstring(L, val);
    else
        lua_pushnil(L);
    return 1;
}

static int os_cwd(lua_State* L) {
    host_gate(L, Capability::Process, "scl.os/cwd");
    static constexpr int CWD_BUF_SIZE = 4096;
    char buf[CWD_BUF_SIZE];
    if (!getcwd(buf, CWD_BUF_SIZE))
        return luaL_error(L, "scl.os/cwd: getcwd failed");
    lua_pushstring(L, buf);
    return 1;
}

static const luaL_Reg os_funcs[] = {
    {"exit", os_exit},
    {"args", os_args},
    {"exec", os_exec},
    {"env",  os_env},
    {"cwd",  os_cwd},
    {nullptr, nullptr}
};

// ---------------------------------------------------------------------------
// Registration helper
// ---------------------------------------------------------------------------

/// Register a luaL_Reg array as a global table AND in package.loaded.
/// Each function gets `caps_ud` as a lightuserdata upvalue at index 1.
static void register_module_table(lua_State* L, const char* global_name,
                                  const char* require_name,
                                  const luaL_Reg* funcs, void* caps_ud) {
    lua_newtable(L);
    for (const luaL_Reg* f = funcs; f->name; f++) {
        lua_pushlightuserdata(L, caps_ud);
        lua_pushcclosure(L, f->func, 1);
        lua_setfield(L, -2, f->name);
    }
    lua_pushvalue(L, -1);
    lua_setglobal(L, global_name);

    lua_getglobal(L, "package");
    lua_getfield(L, -1, "loaded");
    lua_pushvalue(L, -3);
    lua_setfield(L, -2, require_name);
    lua_pop(L, 3);
}

// ---------------------------------------------------------------------------
// Public entry point
// ---------------------------------------------------------------------------

void register_all_host_modules(lua_State* L, void* caps_ud) {
    register_module_table(L, "scl_io",   "scl.io",   io_funcs,   caps_ud);
    register_module_table(L, "scl_str",  "scl.str",  str_funcs,  caps_ud);
    register_module_table(L, "scl_math", "scl.math", math_funcs, caps_ud);
    register_module_table(L, "scl_coll", "scl.coll", coll_funcs, caps_ud);
    register_module_table(L, "scl_fs",   "scl.fs",   fs_funcs,   caps_ud);
    register_module_table(L, "scl_os",   "scl.os",   os_funcs,   caps_ud);
}

} // namespace scl
