# Shionn Language — Syntax Reference v0.1

---

## Comments

```shionn
// single line comment

/*
   multi line comment
*/
```

---

## Variables

```shionn
let x = 10                  // immutable, type inferred
let mut x: int = 10         // mutable, explicit type optional
let x, y, z = 10, 20.2, "joe"  // multi-assign, each inferred
```

### Compound Assignment (mut only)
```shionn
x += 1
x -= 1
x *= 1
x /= 1
```

---

## Print

```shionn
print("hello", x, "world")   // comma separated values
```

---

## Assert

```shionn
assert(x == 10)
assert(result == 30, "custom message")
```

---

## Starter Builtins

These are currently backed by the C runtime in `src/math.c` and `src/string.c`.

### Math
```shionn
let value = abs(0 - 10)      // int -> int
let low = min(10, 20)        // int, int -> int
let high = max(10, 20)       // int, int -> int
let root = sqrt(81.0)        // float -> float
let area = pow(3.0, 2.0)     // float, float -> float
```

### String
```shionn
let name = str_concat("shi", "onn") // string, string -> string
let size = len(name)                // string -> int
let same = str_eq(name, "shionn")   // string, string -> bool
```

---

## Functions

```shionn
func name() {
    // private to file by default
}

func add(left: int, right: int): int {
    return left + right
}

export func name() {
    // visible to other files
}

func main() {
    // entry point — program starts here
}
```

### Import
```shionn
import "file.shn"   // use exported funcs from another file
```

Imports are resolved relative to the file doing the import. Only `export func`
declarations are made visible to the importing file.

---

## Compiler Layout

```text
include/    C headers for the bootstrap compiler and runtime
src/        C implementation of lexer, parser, codegen, and starter runtime
llvm/       generated LLVM IR (`.ll`) from compiled `.shn` files
bin/        compiler executable, linked test binaries, and test logs
obj/        C compiler objects and Shionn-emitted object files
test/       `.shn` smoke tests
doc/        architecture notes and self-hosting plan
```

Build and test:

```bash
make
make run
make test
make clean
```

Compiling a file writes human-readable LLVM IR into `llvm/`:

```bash
./bin/shionn test/basic.shn -o bin/basic
# writes llvm/basic.ll and obj/basic.o
```

---

## Self-Hosting Direction

Shionn is currently bootstrapped in C, but the compiler is being shaped so parts can move into Shionn over time:

1. Keep the lexer/parser/codegen boundaries explicit.
2. Grow enough math, string, array, file, and memory primitives to write compiler code in `.shn`.
3. Emit LLVM IR as the stable middle representation.
4. Use LLVM optimization and target backends for native binaries.
5. Port the lexer first, then parser, semantic analysis, and finally codegen.

See `doc/architecture.md` and `doc/self_hosting.md`.

---

## Control Flow

### if / else if / else
```shionn
if x > 10 {

} else if x == 5 {

} else {

}
```

### for
```shionn
for (let i = 0; i < 10; i++) {

}
```

### while
```shionn
while (x > 0) {

}
```

### switch
```shionn
switch x {
    case 1 {
        // isolated by default, no fallthrough
        break
    }
    case 2 {
        break
    }
}
```

Each `case` is isolated by default. Use `break` to exit early from loops or a
switch case.

---
