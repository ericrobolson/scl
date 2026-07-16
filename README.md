# SCL -- Sickle

Scheme core + Clojure syntax sugar, compiled to Lua 5.4.

A language runtime for building CLI applications. Single C++ binary built with Zig, embeds the Lua 5.4 VM. Cross-compiles to macOS, Windows, Linux, and WebAssembly via Zig toolchain.

## Quick Start

```bash
# Build
make build

# Run a program
make run -- run examples/hello.scl

# Start the REPL
make run -- repl

# Scaffold a new project
make run -- new myapp

# Run tests
make test
```

## Example

```scheme
(ns myapp.core
  (:require [scl.io :as io]))

(defn greet [name]
  (io/println name))

(defn main [args]
  (greet "hello from scl!"))
```

```
$ scl run src/myapp/core.scl
hello from scl!
```

## Language

SCL combines Scheme semantics (closures, tail calls, first-class functions, lexical scope) with Clojure syntax sugar (`[]` vectors, `{}` maps, `:keywords`, `defn`, `let`, `ns`).

### Special Forms

| Form | Example |
|------|---------|
| `def` | `(def x 42)` |
| `defn` | `(defn greet [name] (io/println name))` |
| `fn` | `(fn [x] (+ x 1))` |
| `let` | `(let [x 1 y 2] (+ x y))` |
| `if` | `(if (> x 0) "pos" "neg")` |
| `do` | `(do (println "a") (println "b"))` |
| `ns` | `(ns myapp.core (:require [scl.io :as io]))` |
| `try/catch` | `(try (/ 1 0) (catch e (println e)))` |
| `loop/recur` | `(loop [i 0] (if (< i 10) (recur (+ i 1))))` |
| `lua` | `(lua "print('raw lua')")` |

### Host API Modules

| Module | Functions |
|--------|-----------|
| `scl.io` | `println`, `print`, `slurp`, `spit` |
| `scl.str` | `format`, `split`, `join`, `trim`, `starts-with?`, `ends-with?`, `replace`, `upper`, `lower`, `length` |
| `scl.math` | `abs`, `min`, `max`, `floor`, `ceil`, `round`, `mod`, `pow`, `sqrt` |
| `scl.coll` | `map`, `filter`, `reduce`, `first`, `rest`, `count`, `conj`, `assoc`, `get`, `keys`, `vals`, `merge`, `concat`, `reverse`, `sort`, `empty?`, `contains?` |
| `scl.fs` | `exists?`, `read-file`, `write-file`, `list-dir`, `mkdir`, `rm`, `stat` |
| `scl.os` | `exit`, `args`, `exec`, `env`, `cwd` |

### Platform Capabilities

Platform-specific code is gated by named capabilities, not raw platform ifdefs.

| Capability | Desktop | iOS/Android | WASM+WASI | WASM freestanding |
|------------|---------|-------------|-----------|-------------------|
| Terminal | yes | no | no | no |
| Filesystem | yes | yes | yes | no |
| Process | yes | no | no | no |
| Network | yes | yes | no | no |
| HotReload | yes | no | no | no |

Runtime detection: `(if (capable? ":filesystem") (slurp "config.toml") default-config)`

## CLI

```
scl new <name>          # scaffold a new project
scl run <file.scl>      # compile + execute
scl build <file.scl>    # compile to .lua
scl repl                # interactive REPL
scl test                # run project tests
```

## Compilation Pipeline

```
Source (.scl) -> Reader -> Macro Expander -> Codegen -> Lua 5.4 VM
```

Each stage is a pure transform. Source maps (`-- @scl:file:line`) enable error traces that reference SCL source locations.

## Building

Requires [Zig](https://ziglang.org/) (0.14+). No other dependencies -- Lua 5.4 and replxx are vendored.

```bash
make build          # debug build
make test           # run doctest suite
make cross          # cross-compile for macOS ARM, macOS Intel, Windows x64
make clean          # remove build artifacts
```

## Project Structure

```
src/
  main.cpp              # CLI dispatch
  scl_platform.h        # capability defines
  core/types.h          # SExpr, LuaChunk, Namespace, etc.
  reader.h/.cpp         # S-expression parser
  macro.h/.cpp          # macro expansion + auto-gensym
  codegen.h/.cpp        # AST -> Lua emission
  vm.h/.cpp             # Lua VM wrapper + host API
  repl.h/.cpp           # interactive REPL
  test_runner.h/.cpp    # test discovery + execution
  project.h/.cpp        # scaffolding + TOML parsing
tests/                  # doctest test suite
vendor/                 # Lua 5.4, replxx, doctest
pseudo/                 # pseudocode specification
```

## Design

See [design.md](design.md) for the full language specification.
