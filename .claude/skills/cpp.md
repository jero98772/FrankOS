# C++ Skill

FrankOS uses C++17 in freestanding mode.

## Constraints
- **No exceptions** (`-fno-exceptions`)
- **No RTTI** (`-fno-rtti`)
- **No libstdc++** — no STL containers, no `<iostream>`, no `new`/`delete`
- **No stack protector** (`-fno-stack-protector`)
- **No thread-local storage**
- Custom fixed-width types: `u8`, `u16`, `u32`, `u64` (from `kernel.h`)

## Allowed C++ Features
- Classes, structs, enums (`enum class`)
- Templates (used sparingly)
- `constexpr`, `inline` functions
- Scoped namespaces
- Function overloading
- References (but careful with ABI)

## Style
- `#pragma once` for headers
- Snake case for functions: `memory_init`, `scheduler_yield`
- PascalCase for types: `HeapStats`, `ProcessState`
- No `using namespace std;` (no std at all)
- Prefer `u32` over `int` for portability
