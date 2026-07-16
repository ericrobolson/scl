# SCL — Sickle

**Scheme core + Clojure syntax sugar, compiled to Lua 5.4**

A language runtime environment for building CLI applications. Single C++ binary built with Zig, embeds the Lua 5.4 VM. Cross-compiles to PC, Mac, mobile (iOS/Android), and WebAssembly via Zig toolchain.

---

## Design Decisions

### Language Semantics
- **Base:** Scheme (R7RS-small subset) — closures, tail calls, first-class functions, lexical scope
- **Syntax sugar:** Clojure-style — `[]` for vectors, `{}` for maps, `:keywords`, `(ns ...)`, `(defn ...)`, `(def ...)`, `(let [...] ...)`
- **Macros:** Clojure-style auto-gensym (`symbol#` generates unique `symbol_G0042` during macro expansion). `(gensym "prefix")` available for manual use in complex macros
- **Concurrency:** Lua coroutines exposed as `(coroutine ...)`, `(yield ...)`, `(resume ...)`. No `call/cc`
- **Exceptions:** `(try ... (catch e ...))` compiles to Lua `pcall`
- **Mutability:** Mutable by default (Lua tables). Immutability enforcement mode planned for later
- **Types:** Dynamic. No static type system in v1
- **Module system:** `(ns name (:require [...]))` — compiles to Lua `require()`
- **Truthiness:** Lua model — only `nil` and `false` are falsy, everything else is truthy
- **Varargs:** `(defn foo [x & rest] ...)` — rest args, compiles to Lua `...`
- **Multi-arity:** `(defn foo ([x] ...) ([x y] ...))` — dispatch by arg count, compiles to `if select('#', ...) == N` branches
- **Destructuring:** Clojure-style in `let`, `fn`, `defn` — sequential `[x y & rest]` and associative `{:keys [a b]}`
- **Docstrings:** `(defn foo "does the thing" [x] ...)` — stored as metadata, accessible via REPL `:h`
- **Lua interop:** `(lua "raw lua code")` — escape hatch for raw Lua emission, no compilation
- **Shebang:** `#!/usr/bin/env scl run` supported — reader skips `#!` first line
- **Polymorphism:** Data + functions only in v1. No protocols, interfaces, or multimethods
- **Dependencies:** No package manager. Projects are self-contained. Shared code via filesystem paths in `:require`

### Compilation Pipeline

```
Source (.scl)
  -> Reader (C++, parses S-exprs + [] {} : literals, skips #! shebang)
  -> Macro Expander (C++, auto-gensym, defmacro, docstring extraction)
  -> IR (simple AST, each node carries source file + line number)
  -> Lua Codegen (C++, emits .lua with source map comments)
  -> Lua 5.4 VM (embedded in scl binary)
```

### Source Maps

Every emitted Lua line includes a source map comment so errors trace back to `.scl`:

```lua
-- @scl:src/myapp/core.scl:12
local _m = require("myapp.core")
-- @scl:src/myapp/core.scl:13
return _m["greet"]("world")
```

The runtime error handler parses `-- @scl:` comments to rewrite Lua stack traces into SCL file/line references:

```
Error: attempt to call a nil value
  at myapp.core/greet (src/myapp/core.scl:12)
  at myapp.core/main (src/myapp/core.scl:18)
```

### Hot Reload Model

Function calls always go through namespace table lookup, never captured as direct references:

```lua
-- CORRECT codegen — picks up reloads
local _m = require("myapp.core")
return _m["greet"]("world")

-- WRONG — captures reference, misses reloads
local greet = require("myapp.core").greet
return greet("world")
```

Reload sequence:
1. Find source file for module
2. Read + recompile to Lua
3. Clear `package.loaded["module.name"]`
4. Re-execute module Lua code
5. Future calls through `require()["fn"]` pick up new definitions

Two reload modes:
- `:r module` — full reload, state resets
- `:r! module` — soft reload, only replace `defn`s, preserve `def`s

---

## Platform Capability System

Platform-specific code is gated by named capabilities, not raw platform ifdefs. A single header (`scl_platform.h`) maps target triples to capabilities. All other code checks `SCL_CAP_*` defines.

### Capability Definitions

| Capability | Description | Gates |
|---|---|---|
| `SCL_CAP_TERMINAL` | Interactive terminal IO | replxx REPL, ANSI colors, raw input, multiline editing |
| `SCL_CAP_FILESYSTEM` | File read/write access | `scl.fs` module, `slurp`/`spit`, project scaffold, init files |
| `SCL_CAP_PROCESS` | Process spawning and env | `scl.os/exec`, `scl.os/env`, shebang support |
| `SCL_CAP_NETWORK` | TCP/HTTP (v2) | future `scl.http`, `scl.tcp` |
| `SCL_CAP_HOTRELOAD` | Filesystem watch + reload | `:r` commands, mtime checks — requires `SCL_CAP_FILESYSTEM` |

### Platform → Capability Matrix

| Target | Triple | TERMINAL | FILESYSTEM | PROCESS | NETWORK | HOTRELOAD |
|---|---|---|---|---|---|---|
| macOS ARM | `aarch64-macos` | yes | yes | yes | yes | yes |
| macOS Intel | `x86_64-macos` | yes | yes | yes | yes | yes |
| Windows x64 | `x86_64-windows` | yes | yes | yes | yes | yes |
| Linux x64 | `x86_64-linux` | yes | yes | yes | yes | yes |
| iOS | `aarch64-ios` | no | yes | no | yes | no |
| Android ARM | `aarch64-linux-android` | no | yes | no | yes | no |
| WASM (WASI) | `wasm32-wasi` | no | yes | no | no | no |
| WASM (freestanding) | `wasm32-freestanding` | no | no | no | no | no |

### Runtime Feature Detection

Host API modules that require a capability are still registered on all platforms, but their functions throw a clear error when the capability is absent:

```scheme
;; on wasm32-freestanding:
(scl.fs/read-file "foo.txt")
;; => Error: scl.fs/read-file requires :filesystem capability (not available on this platform)
```

SCL code can feature-detect at runtime:

```scheme
(if (capable? :filesystem)
  (slurp "config.toml")
  (default-config))
```

Built-in `(capable? capability-keyword)` returns true/false. Available keywords mirror capability names: `:terminal`, `:filesystem`, `:process`, `:network`, `:hotreload`.

### Implementation

`scl_platform.h` is the single point of truth:

```cpp
#pragma once

#if defined(__wasm__) && defined(__wasi__)
  #define SCL_CAP_FILESYSTEM
#elif defined(__wasm__)
  // freestanding WASM — no capabilities
#elif defined(__APPLE__) && (TARGET_OS_IOS || TARGET_OS_TV)
  #define SCL_CAP_FILESYSTEM
  #define SCL_CAP_NETWORK
#elif defined(__ANDROID__)
  #define SCL_CAP_FILESYSTEM
  #define SCL_CAP_NETWORK
#else
  // Desktop: full capabilities
  #define SCL_CAP_TERMINAL
  #define SCL_CAP_FILESYSTEM
  #define SCL_CAP_PROCESS
  #define SCL_CAP_NETWORK
  #define SCL_CAP_HOTRELOAD
#endif
```

---

## CLI Interface

```
scl new <name>          # scaffold a new project
scl run <file.scl>      # compile to Lua + execute
scl build <file.scl>    # compile to .lua, output to build/
scl repl                # interactive REPL
scl test                # run project tests
```

### Entry Point

Every app has a `(defn main [args] ...)`:

```scheme
(ns myapp.core)

(defn main [args]
  (println "hello" (first args)))
```

### Test Runner

`scl test` discovers and runs test files. Convention:

```
src/
  myapp/
    core.scl
tests/
  myapp/
    core_test.scl
```

Test files use built-in test forms:

```scheme
(ns myapp.core-test
  (:require [myapp.core :as core]))

(deftest greet-returns-hello
  (assert= (core/greet "world") "hello world"))

(deftest greet-handles-nil
  (assert= (core/greet nil) "hello "))

(deftest math-basics
  (assert= (+ 1 2) 3)
  (assert-truthy (> 10 5))
  (assert-throws (/ 1 0)))
```

Built-in test assertions:
- `(assert= actual expected)` — equality
- `(assert-truthy expr)` — truthy check
- `(assert-falsy expr)` — falsy check
- `(assert-throws expr)` — expects an error
- `(assert-match pattern actual)` — pattern/regex match

`scl test` output:

```
Running tests...

myapp.core-test
  greet-returns-hello .............. PASS
  greet-handles-nil ................ PASS
  math-basics ...................... PASS

3 tests, 5 assertions, 0 failures
```

---

## REPL — iex-style

*Requires `SCL_CAP_TERMINAL`.*

Interactive REPL powered by replxx (C++ readline library). Features:

- **Tab completion** — modules, functions, variables, keywords from live VM state
- **Persistent history** — saved to `~/.scl/history`, survives sessions (requires `SCL_CAP_FILESYSTEM`)
- **Multiline editing** — detects unbalanced parens, continues on next line with `...>` prompt
- **Syntax highlighting** — keywords, strings, numbers colored in the input line
- **Hot reload** — `:r module` recompiles from source and reloads into running VM (requires `SCL_CAP_HOTRELOAD`)

### REPL Commands

| Command      | Action                                              | Capability Required |
|--------------|-----------------------------------------------------|---------------------|
| `:r module`  | Full reload — recompile + reset state               | `HOTRELOAD` |
| `:r! module` | Soft reload — replace functions, keep data           | `HOTRELOAD` |
| `:r *`       | Reload all changed modules (checks mtime)            | `HOTRELOAD` |
| `:h symbol`  | Show docstring                                       | — |
| `:v N`       | Recall result of expression N                        | — |
| `:env`       | Show all bindings in current namespace               | — |
| `:ns name`   | Switch active namespace                              | — |
| `:t expr`    | Show type of expression result                       | — |
| `:reset`     | Clear all user state, restart VM                     | — |
| `:q`         | Quit                                                 | — |

### Init Files

- `~/.scl/init.scl` — global, runs on every REPL boot (requires `SCL_CAP_FILESYSTEM`)
- `.scl_init` — project-local, runs after global init (requires `SCL_CAP_FILESYSTEM`)

```scheme
;; ~/.scl/init.scl
(require 'scl.string)
(require 'scl.io)
```

---

## Host API — v1 (CLI Only)

Layered approach. v1 is CLI-only, minimal. Modules are gated by capabilities:

| Module | Functions | Capability |
|---|---|---|
| `scl.io` | `println`, `print`, `read-line`, `slurp`, `spit` | `FILESYSTEM` (for `slurp`/`spit`); `println`/`print` always available via stdout shim |
| `scl.fs` | `exists?`, `read-file`, `write-file`, `list-dir`, `mkdir`, `rm`, `stat` | `FILESYSTEM` |
| `scl.os` | `exit`, `env`, `cwd`, `exec`, `args` | `PROCESS` (for `exec`, `env`, `cwd`); `exit`/`args` always available |
| `scl.str` | `str`, `split`, `join`, `trim`, `starts-with?`, `ends-with?`, `replace`, `format` | — (pure computation) |
| `scl.math` | `+`, `-`, `*`, `/`, `mod`, `abs`, `min`, `max`, `floor`, `ceil`, `round` | — (pure computation) |
| `scl.coll` | `map`, `filter`, `reduce`, `first`, `rest`, `count`, `conj`, `assoc`, `dissoc`, `get`, `keys`, `vals`, `merge` | — (pure computation) |
| `scl.test` | `deftest`, `assert=`, `assert-truthy`, `assert-falsy`, `assert-throws`, `assert-match` | — |

### Future Layers

- **v2 — Network:** `scl.http`, `scl.tcp`, `scl.json` — requires `NETWORK`
- **v3 — GUI:** `scl.sdl`, `scl.imgui`, `scl.gl` — native only, no WASM

---

## Project Structure

`scl new myapp` scaffolds (requires `SCL_CAP_FILESYSTEM`):

```
myapp/
  src/
    myapp/
      core.scl            # (ns myapp.core) with (defn main [args] ...)
  tests/
    myapp/
      core_test.scl       # (ns myapp.core-test) with sample test
  .scl_init               # project REPL init
  scl.toml                # project config (name, version, deps)
```

### scl.toml

```toml
[project]
name = "myapp"
version = "0.1.0"
entry = "src/myapp/core.scl"

[test]
dir = "tests"
```

---

## Build Architecture

The `scl` binary is a C++ program built with Zig:

```
scl/
  src/
    main.cpp              # CLI dispatch (new, run, build, repl, test)
    scl_platform.h        # capability defines — single point of truth
    reader.cpp            # S-expression reader + Clojure literals
    macro.cpp             # macro expander + auto-gensym
    codegen.cpp           # AST -> Lua code emission
    repl.cpp              # REPL loop with replxx (SCL_CAP_TERMINAL only)
    vm.cpp                # Lua 5.4 VM wrapper + host API registration
    test_runner.cpp       # test discovery + execution
  vendor/
    lua-5.4/              # Lua 5.4 source
    replxx/               # replxx source (excluded from WASM builds)
  tests/
    main.cpp              # doctest entry
    test_reader.cpp
    test_macro.cpp
    test_codegen.cpp
  build.zig
  Makefile                # wraps zig build targets
```

### Special Forms

These are handled directly by the compiler, not as function calls:

| Form | Compiles to |
|------|-------------|
| `(def name value)` | `name = value` (module-level Lua local) |
| `(defn name [args] body)` | `function name(args) ... end` |
| `(fn [args] body)` | `function(args) ... end` |
| `(let [bindings] body)` | `local` bindings in Lua block |
| `(if test then else)` | `if test then ... else ... end` |
| `(do exprs...)` | `do ... end` block |
| `(quote form)` / `'form` | data literal (table representation of AST) |
| `(defmacro name [args] body)` | compile-time only, not emitted to Lua |
| `(ns name (:require [...]))` | `local M = {}; ... return M` module pattern |
| `(try body (catch e handler))` | `pcall(function() body end)` |
| `(coroutine (fn [] body))` | `coroutine.create(function() body end)` |
| `(yield value)` | `coroutine.yield(value)` |
| `(resume co)` | `coroutine.resume(co)` |
| `(loop [bindings] body)` / `(recur args)` | `while true do ... end` with reassignment |
| `(deftest name body)` | test registration (test runner only) |
| `(lua "code")` | raw Lua passthrough, emitted verbatim |

### C++ Test Suite

Tests use [doctest](https://github.com/doctest/doctest) (vendored at `vendor/doctest/doctest.h`). Test binary built via `zig build test` / `make test`.

Entry point: `tests/main.cpp` (doctest auto-main).

| Test Module | Covers | Strategy |
|---|---|---|
| `test_reader.cpp` | S-expression parsing | Feed source strings → assert SExpr tree structure. Covers: parens, vectors `[]`, maps `{}`, keywords `:foo`, strings, numbers, booleans, nil, nested expressions, shebang `#!` skip, whitespace/comment handling, unbalanced paren errors |
| `test_macro.cpp` | Macro expansion | Feed AST with defmacro → assert expanded AST. Covers: simple substitution, auto-gensym `symbol#` uniqueness, nested macros, gensym counter isolation, docstring extraction |
| `test_codegen.cpp` | Lua code emission | Feed AST nodes → assert emitted Lua strings. Covers: every special form (def, defn, fn, let, if, do, ns, try/catch, loop/recur, coroutine/yield/resume, lua interop), multi-arity dispatch, sequential/associative destructuring, source map comments `-- @scl:`, module pattern (`local M = {}; return M`), hot-reload-safe codegen (table lookup, not captured references) |
| `test_vm.cpp` | Lua VM wrapper | Feed Lua chunks → assert execution results. Covers: host API registration, `capable?` runtime detection, capability-gated module error messages, error rewriting (Lua stack trace → SCL source mapping), module loading/require, `package.loaded` management |
| `test_platform.cpp` | Capability system | Assert capability defines match expected values for current compilation target. Covers: `SCL_CAP_*` define presence/absence, `scl_platform.h` consistency |

Test conventions:
- Table-driven `TEST_CASE` / `SUBCASE` — minimum 3 subcases per function (happy, edge, error)
- No mocks — reader/macro/codegen are pure transforms; VM tests use a real Lua state
- Source strings tested with raw string literals for readability
- Codegen tests compare against expected Lua output strings (not AST equality)

### Cross-Platform Targets

| Target | Zig Target Triple | Notes |
|--------|-------------------|-------|
| macOS ARM | `aarch64-macos` | Native dev machine |
| macOS Intel | `x86_64-macos` | Legacy Mac support |
| Windows x64 | `x86_64-windows` | Cross-compiled |
| Linux x64 | `x86_64-linux` | Servers, CI |
| iOS | `aarch64-ios` | Mobile — needs Xcode for signing |
| Android ARM | `aarch64-linux-android` | Mobile — needs Gradle for APK |
| WASM (WASI) | `wasm32-wasi` | CLI-like use — has filesystem via WASI |
| WASM (freestanding) | `wasm32-freestanding` | Browser embedding — JS host provides IO |

---

## Example Program

```scheme
(ns myapp.core
  (:require [scl.io :as io]
            [scl.str :as str]
            [scl.os :as os]))

(defn greet
  "Greet a person by name."
  [name]
  (str/format "hello, {}!" name))

(defn main [args]
  (if (empty? args)
    (io/println (greet "world"))
    (io/println (greet (first args)))))
```

```
$ scl run src/myapp/core.scl
hello, world!

$ scl run src/myapp/core.scl -- eric
hello, eric!
```

### Destructuring Examples

```scheme
;; sequential destructuring
(let [[x y & rest] [1 2 3 4 5]]
  (println x)         ;; 1
  (println y)         ;; 2
  (println rest))     ;; (3 4 5)

;; associative destructuring
(let [{:keys [name age]} {:name "eric" :age 30}]
  (println name age))  ;; eric 30

;; in function args
(defn handle-request [{:keys [method path]}]
  (println method path))

;; multi-arity
(defn connect
  ([host] (connect host 8080))
  ([host port] (println "connecting to" host ":" port)))
```

### Varargs & Shebang Example

```scheme
#!/usr/bin/env scl run
(ns script.core
  (:require [scl.io :as io]))

(defn log [& msgs]
  (io/println (apply str msgs)))

(defn main [args]
  (log "got " (count args) " arguments"))
```

### Capability Detection Example

```scheme
(ns myapp.core
  (:require [scl.io :as io]))

(defn load-config []
  (if (capable? :filesystem)
    (io/slurp "config.toml")
    {:port 8080 :host "localhost"}))

(defn main [args]
  (let [config (load-config)]
    (io/println "config:" config)))
```
