#pragma once
/// @file host_api.h
/// @brief SCL host API — Lua C callback modules for scl.io, scl.str,
///        scl.math, scl.coll, scl.fs, scl.os.

#include "core/types.h"
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace scl {

/// Retrieve the capabilities vector from the Lua upvalue at index 1.
/// Every host callback stores a lightuserdata pointing to
/// `const std::vector<Capability>*` as its first (and only) upvalue.
const std::vector<Capability>* host_get_caps(lua_State* L);

/// Gate a host function on a required capability.
/// Raises luaL_error (long-jumps) if the capability is absent.
void host_gate(lua_State* L, Capability required, const char* fn_name);

/// Return the keyword string for a capability (e.g., ":terminal").
const char* capability_keyword(Capability cap);

/// Register all host API modules (scl.io, scl.str, scl.math, scl.coll,
/// scl.fs, scl.os) into the given Lua state.
/// @param caps_ud  void* pointing to the VM's `std::vector<Capability>`.
void register_all_host_modules(lua_State* L, void* caps_ud);

} // namespace scl
