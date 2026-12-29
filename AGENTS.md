# zsim Engineering & Agent Guide

## Build & Test (CMake + Ninja)

- Configure: `cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo`
- Build: `cmake --build build`
- Test (GoogleTest unit tests + Verilator difftest when available):
  `ctest --test-dir build --output-on-failure`
- Docs (optional, requires Doxygen): `cmake --build build --target docs`
- Override CIRCT path if needed: `-DCIRCT_ROOT=/path/to/circt`

`tools/circt/` contains the local prebuilt CIRCT/MLIR/LLVM toolchain and is
gitignored. `CMAKE_EXPORT_COMPILE_COMMANDS` is enabled by default, producing
`build/compile_commands.json` for `clangd` and `clang-tidy`. Always run the
build and `ctest` after C++ changes.

## Formatting & Static Analysis

This repository aligns with `llvm/circt` tooling conventions:

- `.clang-format`: `BasedOnStyle: LLVM` (2-space indent, 80-column limit,
  right-aligned `*`/`&`, LF endings). Run `cmake --build build --target format`
  or `format-check` (enforced by `.github/workflows/ci.yml`).
- `.editorconfig`: UTF-8, LF, 2 spaces, trailing newline.
- `.clang-tidy`: adapted from `llvm/circt/.clang-tidy` (scoped to `include/`,
  `lib/`, and `src/`). Run `cmake --build build --target tidy` when
  `clang-tidy` is available.

## Directory Layout (LLVM / CIRCT)

- `include/zsim/`: public headers (types, declarations, tiny inline helpers).
- `lib/`: core library implementation (`zsim_core` static library).
- `src/`: CLI driver entry (`main.cpp`).
- `unittests/`: GoogleTest C++ unit tests.
- `test/`: hand-written MLIR regression fixtures grouped by dialect (`Comb/`,
  `Seq/`).
- `integration_test/`: RTL `.v` sources (`rtl/`) and Verilator lock-step
  difftests (`difftest/`); lowered `.mlir` files are generated under `build/`.

## Coding & Documentation Conventions (LLVM / CIRCT)

- Public headers live under `include/zsim/` as `UpperCamelCase.h` with
  80-column LLVM banners, `-*- C++ -*-` mode lines, and `#ifndef ZSIM_<NAME>_H`
  include guards (enforced by `llvm-header-guard`).
- Follow MLIR/CIRCT naming (`CamelCase` types/enums, `camelBack` functions,
  members, parameters, and local variables).
- Write all comments in concise, technical English using Doxygen `///` above
  public types and non-trivial functions/methods, `/// \file` in header
  banners, and `\returns` on non-void public APIs. Avoid redundant comments.
- Avoid `<iostream>` (use `llvm::raw_ostream`), compile with
  `-fno-rtti -fno-exceptions` and zero `-Wall -Wextra` warnings, and report
  errors via `llvm::Error` / `llvm::Expected`.

## Branch & Commit Conventions

- `main`: default branch synced with `origin/main`.
- Keep commits small, focused, and verified before pushing.
