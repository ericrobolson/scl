# SCL Architecture

## Dependency Flow

```
CLI (main.cpp)
  └─> Command Dispatch
        ├─> scl run <file>
        │     ├─> Reader (source string → SExpr tree)
        │     ├─> Macro Expander (SExpr → expanded SExpr, auto-gensym)
        │     ├─> Codegen (SExpr → LuaChunk with source maps)
        │     └─> VM (execute LuaChunk in embedded Lua 5.4)
        │           ├─> Host API (scl.io, scl.str, scl.math, scl.os, scl.fs)
        │           └─> Error Rewriter (Lua traces → SCL source locations)
        │
        ├─> scl build <file>
        │     ├─> Reader → Macro → Codegen (same pipeline)
        │     └─> Write .lua to build/
        │
        ├─> scl repl (SCL_CAP_TERMINAL only)
        │     ├─> Reader → Macro → Codegen → VM (per expression)
        │     ├─> REPL Commands (:r, :h, :env, :ns, :q, etc.)
        │     └─> Hot Reload (recompile + reload module in VM)
        │
        ├─> scl test
        │     ├─> Discover *_test.scl files
        │     ├─> Reader → Macro → Codegen → VM (per test file)
        │     └─> Result Reporter
        │
        └─> scl new <name>
              └─> Project Scaffolder (create dirs + template files)
```

## Directory Structure

```
projects/scl/
├── ARCHITECTURE.md          # This file
├── CLAUDE.md                # Project rules and agent instructions
├── CODING_PHILOSOPHY.md     # Design principles
├── design.md                # Language design specification
├── Makefile                 # build, test, clean, run, cross
├── build.zig                # Zig build script
├── setup_vendor.sh          # Download vendored dependencies
│
├── src/
│   ├── main.cpp             # CLI dispatch (new, run, build, repl, test)
│   ├── scl_platform.h       # Capability defines (SCL_CAP_*)
│   │
│   ├── core/
│   │   └── types.h          # SExpr, SourceLoc, LuaChunk, Namespace, etc.
│   │
│   ├── reader.h / .cpp      # S-expression parser
│   ├── macro.h / .cpp        # Macro expansion + auto-gensym
│   ├── codegen.h / .cpp      # AST → Lua 5.4 code emission
│   ├── vm.h / .cpp           # Lua VM wrapper + host API
│   ├── repl.h / .cpp         # Interactive REPL (CAP_TERMINAL)
│   ├── test_runner.h / .cpp  # Test discovery + execution
│   └── project.h / .cpp      # Scaffolding + scl.toml parsing
│
├── tests/
│   ├── main.cpp             # doctest entry point
│   ├── test_reader.cpp
│   ├── test_macro.cpp
│   ├── test_codegen.cpp
│   ├── test_vm.cpp
│   └── test_platform.cpp
│
├── vendor/
│   ├── lua/                 # Lua 5.4 source (C)
│   ├── replxx/              # replxx readline library (C++)
│   └── doctest/doctest.h    # Test framework
│
├── pseudo/                  # Pseudocode specification
│   ├── INDEX.md
│   ├── models.pseudo
│   ├── commands.pseudo
│   ├── reader.pseudo
│   ├── macro.pseudo
│   ├── codegen.pseudo
│   ├── vm.pseudo
│   ├── repl.pseudo
│   ├── test_runner.pseudo
│   ├── platform.pseudo
│   └── project.pseudo
│
└── designs/                 # Topic-specific design documents
```

## Layer Rules

| Layer | Can | Cannot |
|-------|-----|--------|
| Core (`src/core/`) | Declare types, enums, constants, helper constructors | Contain logic, import other modules |
| Reader (`src/reader.*`) | Parse source strings to SExpr trees | Modify SExprs, access VM, perform IO |
| Macro (`src/macro.*`) | Expand macros, resolve gensyms, extract docstrings | Emit Lua, access VM |
| Codegen (`src/codegen.*`) | Emit Lua source, generate source maps | Execute Lua, access filesystem |
| VM (`src/vm.*`) | Manage Lua state, register host API, rewrite errors | Parse source, expand macros |
| REPL (`src/repl.*`) | Run the full pipeline interactively, hot-reload | Bypass the pipeline stages |
| Test Runner (`src/test_runner.*`) | Discover tests, run pipeline, report results | Define test assertions (those are in the VM's host API) |
| Project (`src/project.*`) | Scaffold directories, parse TOML | Access VM, pipeline stages |
| Platform (`src/scl_platform.h`) | Define capability macros per target | Contain logic, define functions |

## Data Flow: `scl run src/myapp/core.scl`

```
main.cpp receives "run" command + file path
  → project::read_file("src/myapp/core.scl") → source string
    → reader::read_all(source, "src/myapp/core.scl") → vector<SExpr>
      → macro::expand_all(forms, expander_state) → vector<SExpr> (macros resolved)
        → codegen::generate(expanded, "src/myapp/core.scl") → LuaChunk
          → vm.execute(chunk) → runs in Lua 5.4
            → Host API calls (scl_io.println, etc.) → C++ callbacks
            → On error: vm.rewrite_error() → SCL source locations
```

## Data Flow: `scl repl`

```
repl_start() creates VM
  → Load init files (~/.scl/init.scl, .scl_init)
  → Loop:
    → Read line (replxx / stdin)
    → Check paren balance (multiline accumulation)
    → If ":" prefix → dispatch REPL command
    → Otherwise → reader → macro → codegen → vm.execute
    → Print result, store in history
```

## Platform Capability Matrix

| Target | TERMINAL | FILESYSTEM | PROCESS | NETWORK | HOTRELOAD |
|--------|----------|------------|---------|---------|-----------|
| macOS/Linux/Windows | yes | yes | yes | yes | yes |
| iOS/Android | no | yes | no | yes | no |
| WASM (WASI) | no | yes | no | no | no |
| WASM (freestanding) | no | no | no | no | no |
