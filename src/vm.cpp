#include "vm.h"
#include "host_api.h"
#include "scl_platform.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>

namespace scl {

// -- Capability helpers (used by capable_QMARK_) ------------------------------

static bool keyword_to_capability(const char* kw, Capability& out) {
    if (std::strcmp(kw, ":terminal")   == 0) { out = Capability::Terminal;   return true; }
    if (std::strcmp(kw, ":filesystem") == 0) { out = Capability::Filesystem; return true; }
    if (std::strcmp(kw, ":process")    == 0) { out = Capability::Process;    return true; }
    if (std::strcmp(kw, ":network")    == 0) { out = Capability::Network;    return true; }
    if (std::strcmp(kw, ":hotreload")  == 0) { out = Capability::HotReload;  return true; }
    return false;
}

static bool has_capability(const std::vector<Capability>& caps, Capability cap) {
    for (auto c : caps) { if (c == cap) return true; }
    return false;
}

// -- capable_QMARK_ -----------------------------------------------------------

static int scl_capable_qmark(lua_State* L) {
    const auto* caps = host_get_caps(L);
    const char* kw = luaL_checkstring(L, 1);
    Capability cap;
    lua_pushboolean(L, keyword_to_capability(kw, cap) && has_capability(*caps, cap));
    return 1;
}

// -- VM methods ---------------------------------------------------------------

void VM::detect_capabilities() {
    capabilities.clear();
#ifdef SCL_CAP_TERMINAL
    capabilities.push_back(Capability::Terminal);
#endif
#ifdef SCL_CAP_FILESYSTEM
    capabilities.push_back(Capability::Filesystem);
#endif
#ifdef SCL_CAP_PROCESS
    capabilities.push_back(Capability::Process);
#endif
#ifdef SCL_CAP_NETWORK
    capabilities.push_back(Capability::Network);
#endif
#ifdef SCL_CAP_HOTRELOAD
    capabilities.push_back(Capability::HotReload);
#endif
}

void VM::sandbox_globals() {
    // Preserve os.exit before removing the os table.
    lua_getglobal(L, "os");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "exit");
        lua_setglobal(L, "_scl_real_exit");
    }
    lua_pop(L, 1);

    const char* blocked[] = {"io", "os", "debug", "loadfile", "dofile"};
    for (auto n : blocked) { lua_pushnil(L); lua_setglobal(L, n); }
}

void VM::register_host_api() {
    void* ud = static_cast<void*>(&capabilities);
    register_all_host_modules(L, ud);
}

void VM::register_capable_fn() {
    lua_pushlightuserdata(L, static_cast<void*>(&capabilities));
    lua_pushcclosure(L, scl_capable_qmark, 1);
    lua_setglobal(L, "capable_QMARK_");
}

void VM::init() {
    L = luaL_newstate();
    luaL_openlibs(L);
    detect_capabilities();
    sandbox_globals();
    register_host_api();
    register_capable_fn();
}

void VM::destroy() {
    if (L) { lua_close(L); L = nullptr; }
}

lua_State* VM::state() const { return L; }

std::string VM::execute(const LuaChunk& chunk) {
    active_source_maps = chunk.source_map;

    if (luaL_loadstring(L, chunk.lua_source.c_str()) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? rewrite_error(err) : "unknown load error";
        lua_pop(L, 1);
        return msg;
    }
    if (lua_pcall(L, 0, LUA_MULTRET, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? rewrite_error(err) : "unknown runtime error";
        lua_pop(L, 1);
        return msg;
    }
    lua_settop(L, 0);
    return "";
}

std::string VM::execute_main(const LuaChunk& chunk,
                             const std::vector<std::string>& args) {
    active_source_maps = chunk.source_map;

    if (luaL_loadstring(L, chunk.lua_source.c_str()) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? rewrite_error(err) : "unknown load error";
        lua_pop(L, 1);
        return msg;
    }
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? rewrite_error(err) : "unknown runtime error";
        lua_pop(L, 1);
        return msg;
    }

    if (!lua_istable(L, -1)) {
        lua_settop(L, 0);
        return "";
    }

    lua_getfield(L, -1, "main");
    if (!lua_isfunction(L, -1)) {
        lua_settop(L, 0);
        return "";
    }

    lua_newtable(L);
    for (int i = 0; i < static_cast<int>(args.size()); i++) {
        lua_pushstring(L, args[i].c_str());
        lua_rawseti(L, -2, i + 1);
    }

    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? rewrite_error(err) : "unknown runtime error";
        lua_pop(L, 1);
        lua_settop(L, 0);
        return msg;
    }

    lua_settop(L, 0);
    return "";
}

std::string VM::load_module(const std::string& name, const LuaChunk& chunk) {
    active_source_maps = chunk.source_map;

    if (luaL_loadstring(L, chunk.lua_source.c_str()) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? rewrite_error(err) : "unknown load error";
        lua_pop(L, 1);
        return msg;
    }
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        std::string msg = err ? rewrite_error(err) : "unknown runtime error";
        lua_pop(L, 1);
        return msg;
    }
    // Store in package.loaded[name].
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "loaded");
    lua_pushvalue(L, -3);
    lua_setfield(L, -2, name.c_str());
    lua_pop(L, 3);
    return "";
}

void VM::clear_module(const std::string& name) {
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "loaded");
    lua_pushnil(L);
    lua_setfield(L, -2, name.c_str());
    lua_pop(L, 2);
}

// -- Error rewriting ----------------------------------------------------------

std::string VM::rewrite_error(const std::string& error) {
    if (active_source_maps.empty()) return error;

    std::string result;
    size_t pos = 0;
    while (pos < error.size()) {
        size_t eol = error.find('\n', pos);
        if (eol == std::string::npos) eol = error.size();
        std::string line = error.substr(pos, eol - pos);
        pos = (eol < error.size()) ? eol + 1 : error.size();

        // Look for [string "..."]:LINE: and rewrite via source map.
        bool rewritten = false;
        size_t bracket = line.find("[string \"");
        if (bracket != std::string::npos) {
            size_t c1 = line.find("]:", bracket);
            if (c1 != std::string::npos) {
                c1 += 2;
                size_t c2 = line.find(':', c1);
                if (c2 != std::string::npos) {
                    int lua_line = std::atoi(line.substr(c1, c2 - c1).c_str());
                    if (lua_line > 0) {
                        const SourceMapping* best = nullptr;
                        for (const auto& sm : active_source_maps) {
                            if (sm.lua_line <= lua_line &&
                                (!best || sm.lua_line > best->lua_line))
                                best = &sm;
                        }
                        if (best) {
                            int scl_line = best->scl_line + (lua_line - best->lua_line);
                            std::string rest = line.substr(c2 + 1);
                            if (!rest.empty() && rest[0] == ' ') rest = rest.substr(1);
                            result += best->scl_file + ":" +
                                      std::to_string(scl_line) + ": " + rest;
                            rewritten = true;
                        }
                    }
                }
            }
        }
        if (!rewritten) result += line;
        if (pos < error.size()) result += '\n';
    }
    return result;
}

} // namespace scl
