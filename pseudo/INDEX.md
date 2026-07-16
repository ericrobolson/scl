# Pseudocode Index

| Module | Lines | Description |
|--------|-------|-------------|
| [models.pseudo](models.pseudo) | 146 | SExpr types, ASTNode types, Namespace, MacroDef, TestCase/Result, LuaChunk, ProjectConfig, Capability enum |
| [commands.pseudo](commands.pseudo) | 91 | CLI commands (New, Run, Build, REPL, Test), REPL commands, event declarations |
| [reader.pseudo](reader.pseudo) | 217 | S-expression parser — tokenizer, recursive descent, literal handling |
| [macro.pseudo](macro.pseudo) | 182 | Macro expansion — defmacro registration, auto-gensym, AST walk-and-expand |
| [codegen.pseudo](codegen.pseudo) | 480 | AST → Lua 5.4 emission — special forms, source maps, multi-arity, destructuring |
| [vm.pseudo](vm.pseudo) | 199 | Lua VM wrapper — host API registration, capability gating, error rewriting |
| [repl.pseudo](repl.pseudo) | 200 | Interactive REPL — replxx input, hot reload, tab completion, syntax highlighting |
| [test_runner.pseudo](test_runner.pseudo) | 167 | Test discovery, execution, assertion builtins, result reporting |
| [platform.pseudo](platform.pseudo) | 113 | Capability system — platform detection, runtime `capable?`, gated errors |
| [project.pseudo](project.pseudo) | 173 | Project scaffolding (`scl new`), scl.toml parsing |

**Total: 1,968 lines across 10 modules**
