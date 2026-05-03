# Self-Hosting Plan

Self-hosting means the Shionn compiler is eventually written in Shionn and can compile itself.

## Stage 0: C Bootstrap

This is the current stage.

- C lexer/parser/codegen.
- LLVM C API for IR and object emission.
- Tiny C runtime for math and string helpers.
- `.shn` tests compile to native binaries.

The important design choice is keeping frontend phases separate, because those boundaries can be ported one at a time.

## Stage 1: Compiler-Friendly Language Core

Before porting compiler code, Shionn needs a practical core:

- Function parameters and basic typed returns.
- Mutable locals.
- Arrays or slices.
- Struct-like records for tokens and AST nodes.
- String helpers.
- File reading.
- Error reporting.

The starter math and string runtime is the first small step in this direction.

## Stage 2: Shionn Standard Library Seed

Move simple helpers from C into `.shn` once the language can express them:

```text
runtime C helpers -> std/*.shn wrappers -> pure Shionn implementations
```

Some low-level pieces may stay in C or LLVM intrinsics for a while, especially allocation and platform I/O.

## Stage 3: Port the Frontend

Port order should be:

1. Token definitions and lexer.
2. Parser data structures.
3. Parser.
4. Semantic analysis.
5. LLVM IR builder wrappers.

The lexer is usually the best first target because it mostly needs strings, arrays, and clear error reporting.

## Stage 4: Keep LLVM as Middle End and Backend

Self-hosted Shionn should still emit LLVM IR.

Shionn frontend responsibilities:

- Parse source.
- Resolve names.
- Type-check.
- Build a typed intermediate representation.
- Lower to LLVM IR.

LLVM responsibilities:

- Verify IR.
- Optimize IR.
- Emit object files for the target platform.
- Support future targets without writing custom machine code backends.

## Stage 5: Bootstrap Loop

The end goal:

```text
C shionn builds shionn0
shionn0 compiles Shionn compiler source -> shionn1
shionn1 compiles Shionn compiler source -> shionn2
compare shionn1 and shionn2 behavior
```

When `shionn1` and `shionn2` agree across tests, the compiler is meaningfully self-hosted.
