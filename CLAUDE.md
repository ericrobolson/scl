# scl — Project Rules

> Scheme/Clojure language that compiles to Lua 5.4, built as a cross-compilable C++ binary with Zig.

## Hard Invariants

- **Pipeline stages are pure transforms** — reader, macro expander, and codegen take input and produce output with no side effects. Only the VM and REPL have mutable state.
- **Capability-gated platform code** — all platform-specific behavior is gated by `SCL_CAP_*` defines in `scl_platform.h`. Never use raw `#ifdef __wasm__` or `#ifdef __APPLE__` outside that file.
- **Hot-reload-safe codegen** — function calls in emitted Lua always go through namespace table lookup (`M["fn"](...)`), never captured references. Same-namespace calls go through `M["name"]` too.
- **Source maps everywhere** — every emitted Lua line includes a `-- @scl:file:line` comment. Error rewriting depends on this.
- **Identifier mangling** — Clojure-style identifiers are mangled for Lua: `?` → `_QMARK_`, `!` → `_BANG_`, `-` → `_`. The `mangle()` function in codegen.cpp handles this.
- **No magic numbers** — every semantically meaningful literal is a named constant.
- **C++17, no exceptions, no RTTI** — compiler flags: `-std=c++17 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic`.
- **Header-only vendored deps** — Lua 5.4 and replxx vendored in `vendor/`, unmodified. Patches go in wrapper code.
- **Cross-platform** — builds must compile for macOS ARM, macOS Intel, Windows x86_64 via Zig. WASM targets (WASI + freestanding) planned.

## Architecture

- **Core types** (`src/core/`) — SExpr, ASTNode, Namespace, LuaChunk, ProjectConfig. Data only.
- **Reader** (`src/reader.*`) — S-expression parser. Source string → SExpr tree.
- **Macro** (`src/macro.*`) — Macro expansion + auto-gensym. SExpr → expanded SExpr.
- **Codegen** (`src/codegen.*`) — Lua code emission with identifier mangling, operator mapping, source maps. SExpr → LuaChunk.
- **Host API** (`src/host_api.*`) — All Lua C callbacks for scl.io, scl.str, scl.math, scl.coll, scl.fs, scl.os. Capability-gated.
- **VM** (`src/vm.*`) — Lua 5.4 VM wrapper. Lifecycle, module loading, error rewriting, `capable?` builtin.
- **REPL** (`src/repl.*`) — Interactive REPL (SCL_CAP_TERMINAL only). Basic stdin for now.
- **Test Runner** (`src/test_runner.*`) — Test discovery and execution for `scl test`.
- **Project** (`src/project.*`) — Scaffolding (`scl new`), scl.toml parsing, `read_file`/`write_file` utilities.
- **Platform** (`src/scl_platform.h`) — Capability defines. Single point of truth.

See `ARCHITECTURE.md` for dependency flow and directory structure.
See `CODING_PHILOSOPHY.md` for design principles.

## Commands

| Command | Action |
|---------|--------|
| `make run` | Build (ReleaseSafe) and run |
| `make run-debug` | Build (Debug) and run |
| `make build` | Compile via `zig build` |
| `make test` | Run doctest tests via `zig build test` |
| `make clean` | Remove `zig-out/` and `.zig-cache/` |
| `make cross` | Cross-compile for macOS ARM, macOS Intel, Windows x86_64 |

## Compilation Pipeline

```
Source (.scl)
  → Reader (src/reader.cpp)
  → Macro Expander (src/macro.cpp)
  → Codegen (src/codegen.cpp) — includes identifier mangling and operator mapping
  → Lua 5.4 VM (src/vm.cpp) — host API via src/host_api.cpp
```

Each stage is independently testable. The pipeline is wired in `main.cpp`.

## Host API Modules

| Module | Global | Functions |
|--------|--------|-----------|
| `scl.io` | `scl_io` | println, print, read-line, slurp, spit |
| `scl.str` | `scl_str` | format, split, join, trim, starts-with?, ends-with?, replace, upper, lower, length |
| `scl.math` | `scl_math` | abs, min, max, floor, ceil, round, mod, pow, sqrt |
| `scl.coll` | `scl_coll` | map, filter, reduce, first, rest, count, conj, assoc, get, keys, vals, merge, concat, reverse, sort, empty?, contains? |
| `scl.fs` | `scl_fs` | exists?, read-file, write-file, list-dir, mkdir, rm, stat |
| `scl.os` | `scl_os` | exit, args, exec, env, cwd |

Modules are registered both as global tables and in `package.loaded` for `require()`. Functions with `?` or `!` in their names are registered with mangled Lua names (`_QMARK_`, `_BANG_`).

## Operator Mapping

Codegen maps SCL operators to Lua:

| SCL | Lua | Notes |
|-----|-----|-------|
| `+`, `-`, `*`, `/` | `+`, `-`, `*`, `/` | Arithmetic (n-ary fold) |
| `<`, `>`, `<=`, `>=` | `<`, `>`, `<=`, `>=` | Comparison |
| `=` | `==` | Equality |
| `not=` | `~=` | Inequality |
| `mod` | `%` | Modulo |
| `and`, `or` | `and`, `or` | Logical (short-circuit) |
| `not` | `not ` | Unary logical negation |
| `..` | `..` | String concatenation |

## Testing

- **Pipeline stages**: doctest table-driven tests, minimum 3 cases per function (happy, edge, error).
- **VM + host API**: tests use a real Lua state, no mocks.
- **Integration tests**: `tests/test_integration.cpp` runs full SCL programs through the pipeline.
- **No mocks anywhere** — pipeline stages are pure transforms. Feed them data directly.
- **Test files**: `tests/test_<module>.cpp`, one per source module, plus `test_integration.cpp`.

## Documentation Maintenance

After implementing a feature or completing a debugging session:

1. **Update `pseudo/*.pseudo`** if the change adds, removes, or modifies a pipeline stage or data type.
2. **Update `ARCHITECTURE.md`** when the directory structure changes or layer boundaries shift.
3. **Update `pseudo/INDEX.md`** when adding or removing pseudocode modules.

## Pseudocode Contract

Systems must match the logic defined in `pseudo/*.pseudo`. The pseudocode is the specification.

- When code diverges from pseudocode, update the pseudocode first.
- New systems get a pseudocode module before implementation begins.
- See `pseudo/INDEX.md` for the module inventory.

## Conventions

- Naming: `snake_case` for files, functions, variables. `PascalCase` for types, enums.
- Constants: `UPPER_SNAKE_CASE`.
- Namespace: all SCL code lives in `namespace scl {}`.
- Identifier mangling: `?` → `_QMARK_`, `!` → `_BANG_`, `-` → `_` in codegen and host API registration.
- No `#include` cycles. Headers include only what they use.
- Compiler flags: `-std=c++17 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic`.

## Verification Checklist

Before any commit:
```bash
make -s build        # must compile clean
make -s test         # must pass
```

Before merge:
```bash
make -s cross        # must cross-compile for all 3 targets
```
