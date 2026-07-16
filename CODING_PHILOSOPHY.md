# Coding Philosophy

Principles governing all code in this project. Referenced by CLAUDE.md as an invariant.

## Core Principles

### Functional Core / Imperative Shell

All domain logic lives in `src/systems/sim/` as pure free functions operating on `entt::registry`. Pure means: no IO, no database, no network, no global state, no GPU access. Functions take registry references and parameters in, modify registry state or return results.

The imperative shell (`src/shell/`, `main.cpp`) handles all side effects: database access, file IO, SDL2 windowing, audio. The shell calls systems, never the reverse.

This boundary is enforced by convention: sim system headers never `#include` shell, render, or platform headers.

### Command-Driven Mutations

Every state change flows through a serializable command struct. No backdoor writes to the registry or database outside the command dispatch path.

Commands are plain data — POD structs with a `type()` method. The dispatcher validates, routes to a sim system handler, persists via the store, and appends to the event log.

This gives you undo/redo, replay, analytics, and debugging from a single mechanism.

### ECS Composition

Entities are `entt::entity` handles. Components are POD structs with no methods or behavior. Systems are free functions that operate on components via registry queries.

No OOP hierarchies. No virtual methods on domain types. No inheritance for game objects. If two things share behavior, extract a system function that operates on both — not a base class.

Zero-size marker tags for cheap filtering (e.g., `struct PlayerTag {};`).

### Deterministic by Default

Game/domain logic uses a seeded xorshift64* PRNG. Given the same seed and the same command sequence, the output is identical.

The `<random>` STL header is not used. `rand()` is not used.

### Header-Only Vendored Dependencies

Prefer single-header libraries. Vendor them into `vendor/`, unmodified. Never patch vendored source — write wrapper code instead.

Current vendored deps:
- `entt/entt.hpp` — ECS
- `nlohmann/json.hpp` — JSON serialization
- `stb/stb_image.h`, `stb_truetype.h`, `stb_image_write.h` — image/font loading
- `imgui/` — immediate-mode UI (multi-file, but self-contained)
- `gl3w/` — OpenGL function loader
- `lua/` — Lua 5.4 source (compiled as C)
- `doctest/doctest.h` — test framework

## Resource Discipline

### Minimize Allocations

Pre-size vectors with `reserve()`. Reuse buffers across frames — pass containers by reference rather than returning new ones. Prefer stack allocation for small, fixed-size data.

### Integers Over Floats

Default to `int32_t` / `int64_t`. Use fixed-point for fractional values (e.g., currency as cents, percentages as basis points). Every `float` in the codebase must have a comment justifying why integer math is insufficient.

### EnTT Entity Identity

All entities are identified by `entt::entity`. No raw pointer-as-ID schemes, no auto-increment integers for game objects. Serialization converts entity to `uint32_t` for storage.

### Append-Only Event Log

The command log (`event_log` table) is never updated or deleted. Every dispatched command gets a row with session ID, command type, JSON payload, timestamp, and monotonic sequence number.

## Code Organization

### Pseudocode as Contract

Every system has a `.pseudo` file in `pseudo/` written before implementation. The pseudocode is the specification — code that diverges from it is a bug. When the implementation needs to change, update the pseudocode first, then the code.

### Self-Maintaining Documentation

`ARCHITECTURE.md`, `designs/`, and `pseudo/` are updated as part of implementation, never as a separate pass. If a system works differently than the docs describe, the docs are wrong — fix them immediately alongside the code change.

### No Magic Numbers

Every semantically meaningful literal is a `constexpr` at the point it is first written. The only bare literals allowed are `0`, `1`, `true`, `false`, and `nullptr`.

### Small Files, Single Concern

One system per file pair (`.h` + `.cpp`), mirroring pseudocode modules. No monolith files. When a file exceeds ~200 lines, split by sub-concern. Components get one header each in `src/state/components/`.

## Compiler Settings

```
-std=c++17 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic
```

No exceptions — use return codes or `std::optional` for fallible operations. No RTTI — use `enum class` discriminants and EnTT type IDs.

## Testing

### Doctest Table-Driven Tests

Every public sim system function gets a `TEST_CASE` with at least three `SUBCASE` entries: happy path, edge case, error/boundary case.

### No Mocks in Sim Tests

Sim systems are pure — no mocks needed. Create an `entt::registry`, populate it with test components, call the system function, assert registry state.

### Replay-Based Debugging

Reproduce bugs by replaying the command log with the same PRNG seed. If you cannot replay a bug from the event log, the command log is incomplete — add the missing command.

### Migrations Are Append-Only

Never edit an existing SQL migration file. Schema changes are new numbered files. The migration runner applies pending migrations on startup and is idempotent.
