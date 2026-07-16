#include "scl_platform.h"

#ifdef SCL_CAP_TERMINAL

#include "repl.h"
#include "reader.h"
#include "macro.h"
#include "codegen.h"
#include "vm.h"

#include <replxx.hxx>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace scl {

static constexpr int MAX_HISTORY        = 1000;
static constexpr const char* PROMPT     = "user> ";
static constexpr const char* PROMPT_CTN = "...> ";
static constexpr const char* HISTORY_DIR  = ".scl";
static constexpr const char* HISTORY_FILE = ".scl/history";
static constexpr const char* WORD_BREAKS  = " \t\n()[]{}:;\"',`";

static const char* SCL_KEYWORDS[] = {
    "def", "defn", "defmacro", "deftest", "fn", "let", "if", "do",
    "ns", "require", "try", "catch", "loop", "recur", "quote",
    "true", "false", "nil", "and", "or", "not", "mod",
    nullptr
};

struct ReplContext {
    VM* vm;
    ExpanderState expander;
};

// -- Paren balancing ----------------------------------------------------------

static int paren_depth(const std::string& s) {
    int depth = 0;
    bool in_string = false;
    bool escape = false;

    for (size_t i = 0; i < s.size(); i++) {
        char ch = s[i];
        if (escape)    { escape = false; continue; }
        if (ch == '\\' && in_string) { escape = true; continue; }
        if (ch == '"') { in_string = !in_string; continue; }
        if (in_string) continue;
        if (ch == ';') { while (i < s.size() && s[i] != '\n') i++; continue; }
        if (ch == '(' || ch == '[' || ch == '{') depth++;
        if (ch == ')' || ch == ']' || ch == '}') depth--;
    }
    return depth;
}

// -- Tab completion -----------------------------------------------------------

static replxx::Replxx::completions_t completion_hook(
    std::string const& context, int& contextLen, void* ud)
{
    auto* ctx = static_cast<ReplContext*>(ud);
    replxx::Replxx::completions_t completions;

    int start = static_cast<int>(context.size());
    while (start > 0 && !std::strchr(WORD_BREAKS, context[start - 1]))
        start--;
    std::string prefix = context.substr(start);
    contextLen = static_cast<int>(prefix.size());

    auto slash = prefix.find('/');
    if (slash != std::string::npos) {
        std::string alias = prefix.substr(0, slash);
        std::string fn_prefix = prefix.substr(slash + 1);

        lua_State* L = ctx->vm->state();

        lua_getglobal(L, "package");
        lua_getfield(L, -1, "loaded");
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
                const char* mod_name = lua_tostring(L, -2);
                std::string mn(mod_name);
                auto dot = mn.rfind('.');
                std::string short_name = (dot != std::string::npos)
                    ? mn.substr(dot + 1) : mn;

                if (short_name == alias) {
                    lua_pushnil(L);
                    while (lua_next(L, -2) != 0) {
                        if (lua_type(L, -2) == LUA_TSTRING) {
                            const char* fn_name = lua_tostring(L, -2);
                            std::string fn(fn_name);
                            if (fn_prefix.empty() ||
                                fn.substr(0, fn_prefix.size()) == fn_prefix) {
                                completions.emplace_back(
                                    alias + "/" + fn_name,
                                    replxx::Replxx::Color::DEFAULT);
                            }
                        }
                        lua_pop(L, 1);
                    }
                }
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 2);
        return completions;
    }

    for (int i = 0; SCL_KEYWORDS[i]; i++) {
        std::string kw(SCL_KEYWORDS[i]);
        if (prefix.empty() || kw.substr(0, prefix.size()) == prefix)
            completions.emplace_back(kw, replxx::Replxx::Color::BRIGHTBLUE);
    }

    lua_State* L = ctx->vm->state();
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "loaded");
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_type(L, -2) == LUA_TSTRING) {
            const char* mod_name = lua_tostring(L, -2);
            std::string mn(mod_name);
            auto dot = mn.rfind('.');
            std::string short_name = (dot != std::string::npos)
                ? mn.substr(dot + 1) : mn;
            if (prefix.empty() ||
                short_name.substr(0, prefix.size()) == prefix) {
                completions.emplace_back(
                    short_name, replxx::Replxx::Color::BRIGHTCYAN);
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 2);

    return completions;
}

// -- Syntax highlighting ------------------------------------------------------

static bool is_number_str(const std::string& s) {
    if (s.empty()) return false;
    size_t start = (s[0] == '-') ? 1 : 0;
    if (start >= s.size()) return false;
    bool has_dot = false;
    for (size_t i = start; i < s.size(); i++) {
        if (s[i] == '.') { if (has_dot) return false; has_dot = true; }
        else if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

static bool is_keyword_token(const std::string& s) {
    for (int i = 0; SCL_KEYWORDS[i]; i++)
        if (s == SCL_KEYWORDS[i]) return true;
    return false;
}

static void highlighter_hook(std::string const& context,
                              replxx::Replxx::colors_t& colors,
                              void*) {
    using Color = replxx::Replxx::Color;
    size_t i = 0;
    size_t len = context.size();

    while (i < len) {
        char ch = context[i];

        if (ch == ';') {
            while (i < len) { colors[i] = Color::GRAY; i++; }
            break;
        }

        if (ch == '"') {
            colors[i] = Color::BRIGHTGREEN;
            i++;
            while (i < len && context[i] != '"') {
                if (context[i] == '\\' && i + 1 < len) {
                    colors[i] = Color::BRIGHTGREEN; i++;
                }
                colors[i] = Color::BRIGHTGREEN;
                i++;
            }
            if (i < len) { colors[i] = Color::BRIGHTGREEN; i++; }
            continue;
        }

        if (ch == ':' && i + 1 < len && !std::strchr(WORD_BREAKS, context[i+1])) {
            colors[i] = Color::BRIGHTMAGENTA;
            i++;
            while (i < len && !std::strchr(WORD_BREAKS, context[i])) {
                colors[i] = Color::BRIGHTMAGENTA;
                i++;
            }
            continue;
        }

        if (ch == '(' || ch == ')' || ch == '[' || ch == ']' ||
            ch == '{' || ch == '}') {
            colors[i] = Color::BRIGHTCYAN;
            i++;
            continue;
        }

        if (!std::strchr(WORD_BREAKS, ch)) {
            size_t start = i;
            while (i < len && !std::strchr(WORD_BREAKS, context[i])) i++;
            std::string token = context.substr(start, i - start);

            Color c = Color::DEFAULT;
            if (is_keyword_token(token))      c = Color::BRIGHTBLUE;
            else if (is_number_str(token))    c = Color::YELLOW;
            else if (token.find('/') != std::string::npos) c = Color::BRIGHTCYAN;

            for (size_t j = start; j < i; j++) colors[j] = c;
            continue;
        }

        i++;
    }
}

// -- REPL commands ------------------------------------------------------------

static void print_help() {
    std::printf("REPL commands:\n");
    std::printf("  :q      quit\n");
    std::printf("  :h      show this help\n");
    std::printf("  :reset  restart the VM\n");
    std::printf("  :env    show current bindings\n");
}

static bool dispatch_command(const std::string& cmd, VM& vm,
                             ExpanderState& expander) {
    if (cmd == ":q" || cmd == ":quit") return false;
    if (cmd == ":h" || cmd == ":help") { print_help(); return true; }
    if (cmd == ":reset") {
        vm.destroy();
        vm.init();
        expander = ExpanderState{};
        std::printf("VM reset.\n");
        return true;
    }
    if (cmd == ":env") {
        lua_State* L = vm.state();
        lua_pushglobaltable(L);
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING) {
                const char* name = lua_tostring(L, -2);
                if (name[0] != '_')
                    std::printf("  %s = %s\n", name, luaL_tolstring(L, -1, nullptr));
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        return true;
    }
    std::fprintf(stderr, "Unknown command: %s (try :h)\n", cmd.c_str());
    return true;
}

// -- Eval ---------------------------------------------------------------------

static void eval_input(const std::string& input, VM& vm,
                        ExpanderState& expander) {
    auto parsed = read_all(input, "<repl>");
    if (!parsed.error.empty()) {
        std::fprintf(stderr, "%s\n", parsed.error.c_str());
        return;
    }
    if (parsed.forms.empty()) return;

    auto expanded = expand_all(parsed.forms, expander);
    auto chunk = generate(expanded, "<repl>");
    auto err = vm.execute(chunk);
    if (!err.empty()) {
        std::fprintf(stderr, "%s\n", err.c_str());
    }
}

// -- Entry point --------------------------------------------------------------

static std::string history_path() {
    const char* home = std::getenv("HOME");
    if (!home) return "";
    return std::string(home) + "/" + HISTORY_FILE;
}

static void ensure_history_dir() {
    const char* home = std::getenv("HOME");
    if (!home) return;
    std::string dir = std::string(home) + "/" + HISTORY_DIR;
    mkdir(dir.c_str(), 0755);
}

void repl_start() {
    std::printf("SCL REPL (type :h for help, :q to quit)\n");

    VM vm;
    vm.init();

    ReplContext ctx;
    ctx.vm = &vm;

    replxx::Replxx rx;
    rx.set_max_history_size(MAX_HISTORY);
    rx.set_unique_history(true);
    rx.set_word_break_characters(WORD_BREAKS);

    rx.set_completion_callback(
        [&ctx](std::string const& input, int& contextLen) {
            return completion_hook(input, contextLen, &ctx);
        });
    rx.set_highlighter_callback(
        [](std::string const& input, replxx::Replxx::colors_t& colors) {
            highlighter_hook(input, colors, nullptr);
        });

    std::string hp = history_path();
    if (!hp.empty()) {
        ensure_history_dir();
        rx.history_load(hp);
    }

    std::string accumulator;

    while (true) {
        const char* prompt = accumulator.empty() ? PROMPT : PROMPT_CTN;
        const char* line = rx.input(prompt);

        if (!line) {
            std::printf("\n");
            break;
        }

        std::string input(line);

        if (accumulator.empty() && !input.empty() && input[0] == ':') {
            rx.history_add(input);
            if (!dispatch_command(input, vm, ctx.expander)) break;
            continue;
        }

        if (!accumulator.empty()) accumulator += "\n";
        accumulator += input;

        if (paren_depth(accumulator) > 0) continue;

        rx.history_add(accumulator);
        eval_input(accumulator, vm, ctx.expander);
        accumulator.clear();
    }

    if (!hp.empty()) rx.history_save(hp);
    vm.destroy();
}

} // namespace scl

#endif // SCL_CAP_TERMINAL
