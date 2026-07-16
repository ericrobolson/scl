#pragma once

#include "core/types.h"
#include <string>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace scl {

/// Lua 5.4 VM wrapper with host API registration, capability gating,
/// and SCL-aware error rewriting.
class VM {
public:
    /// Create the Lua state, open sandboxed standard libs, and register
    /// the SCL host API tables (scl_io, scl_str, scl_math, scl_os).
    void init();

    /// Close the Lua state and release all resources.
    void destroy();

    /// Execute a compiled LuaChunk.
    /// @return empty string on success, or a rewritten error message.
    std::string execute(const LuaChunk& chunk);

    /// Load a LuaChunk as a named module (accessible via require).
    /// @return empty string on success, or a rewritten error message.
    std::string load_module(const std::string& name, const LuaChunk& chunk);

    /// Remove a previously loaded module from the package.loaded table.
    void clear_module(const std::string& name);

    /// Execute a chunk and call its "main" function with the given args.
    /// @return empty string on success, or a rewritten error message.
    std::string execute_main(const LuaChunk& chunk,
                             const std::vector<std::string>& args);

    /// Raw access to the underlying Lua state (for tests / advanced use).
    lua_State* state() const;

private:
    lua_State* L = nullptr;
    std::vector<Capability> capabilities;
    std::vector<SourceMapping> active_source_maps;

    /// Register all SCL host API tables (scl_io, scl_str, scl_math, scl_os).
    void register_host_api();

    /// Register the global `capable_QMARK_` function.
    void register_capable_fn();

    /// Strip dangerous standard-lib globals (io, os, debug, loadfile, dofile).
    void sandbox_globals();

    /// Build the platform capability list from compile-time defines.
    void detect_capabilities();

    /// Rewrite a Lua error string, replacing Lua-line references with
    /// SCL source locations using the active source maps.
    std::string rewrite_error(const std::string& error);
};

} // namespace scl
