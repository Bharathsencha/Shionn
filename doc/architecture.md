# Shionn Compiler Architecture

Shionn currently uses a C bootstrap compiler. The goal is to keep the pipeline small, visible, and easy to port into Shionn itself.

## Current Pipeline

```text
.shn source
  -> lexer
  -> parser
  -> AST
  -> LLVM IR generation
  -> LLVM object emission
  -> clang final link
  -> native executable
```

The compiler writes readable LLVM IR into `llvm/<source>.ll` before object emission. Native object files are written under `obj/`, keeping `bin/` focused on runnable binaries and test logs.

## LLVM Role

LLVM is Shionn's middle end and backend foundation:

- The Shionn frontend owns syntax, AST shape, type rules, name lookup, and language errors.
- LLVM IR is the compiler's portable low-level representation.
- LLVM verifies the generated module before object emission.
- LLVM's target machine emits native object files.
- `clang` performs the final system link with libc, libm, and Shionn runtime objects from `obj/`.

For now, codegen uses the LLVM C API directly from `src/codegen.c`.

## Runtime Surface

The runtime is intentionally tiny:

- `src/math.c` exposes starter math helpers.
- `src/string.c` exposes starter string helpers.
- `include/math.h` and `include/string.h` declare those helpers while forwarding to the platform C headers with `#include_next`.

The language-level builtin names are lowered to C runtime symbols:

```text
abs(a)              -> shionn_math_abs(a)
min(a, b)           -> shionn_math_min(a, b)
max(a, b)           -> shionn_math_max(a, b)
sqrt(a)             -> shionn_math_sqrt(a)
pow(a, b)           -> shionn_math_pow(a, b)
len(s)              -> shionn_string_len(s)
str_eq(a, b)        -> shionn_string_eq(a, b)
str_concat(a, b)    -> shionn_string_concat(a, b)
```

This gives early `.shn` programs enough utility to start writing compiler-like code without needing a full standard library yet.

## Near-Term Frontend Work

The next compiler pieces should be:

1. Blocks with lexical scopes.
2. Better type checking before LLVM generation.
3. Arrays/slices for token streams and AST node lists.
4. File I/O for reading source files from Shionn code.
5. A Shionn-owned allocator or arena abstraction.

Those are the main ingredients needed before real self-hosted compiler modules become pleasant to write.
