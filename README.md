# zsim

A minimal, CIRCT-based hardware circuit simulator written in C++17, aligned
with LLVM/CIRCT engineering conventions.

## Architecture

`zsim` decouples CIRCT/MLIR frontend parsing from circuit evaluation through a
flattened, immutable IR (`CircuitGraph`):

```text
  Verilog (.v) ──[circt-verilog --ir-hw]──▶ CIRCT MLIR (hw / comb / seq)
                                                     │
                                              MLIRParser (lib/)
                                                     ▼
                                     CircuitGraph (DAG + RegDesc)
                                                     │
                                             Interpreter (lib/)
                                                     ▼
                               CLI (zsim) / Unit Tests / Verilator Difftest
```

Key design choices:

- **Two-pass graph-region parsing**: `hw.module` is an MLIR graph region where
  uses may precede definitions (e.g., register feedback). Pass 1 registers all
  op results; Pass 2 resolves operands, registers, and outputs.
- **Levelized DAG + combinational loop detection**: registers (`OpKind::Reg`)
  act as DAG sources, while write-side timing semantics (`clk`, `next`, `ce`,
  `rst`, `rstAsync`, `clkEdge`) live in `RegDesc`. Kahn topological sort builds
  `evalOrder` and fails fast on combinational loops.
- **Two-phase converging `eval()`**: evaluates combinational logic, samples
  registers into a temporary buffer, commits updates, and iterates to
  convergence—supporting synchronous/asynchronous reset, clock enable, multiple
  clock domains, and derived/divided clocks.
- **Fast-path `PortId` API**: O(1) indexed port access alongside name-based
  lookups for high-throughput lock-step differential testing.

## Directory Layout

The repository follows the LLVM/CIRCT separation of public headers, library
implementations, and tiered tests:

| Path | Purpose |
| :--- | :--- |
| `include/zsim/` | Public headers only (types, declarations, tiny inline helpers); CIRCT/MLIR headers are not exposed |
| `lib/` | Core static library implementation (`libzsim_core.a`) |
| `src/` | Generic CLI driver (`main.cpp`) |
| `unittests/` | GoogleTest C++ unit tests targeting internal APIs and edge cases |
| `test/` | Hand-written minimal `.mlir` fixtures grouped by dialect (`Comb/`, `Seq/`) |
| `integration_test/` | End-to-end RTL sources (`rtl/*.v`) and Verilator lock-step difftests (`difftest/`) |
| `docs/` | Doxygen configuration template (`Doxyfile.in`) |
| `tools/circt/` | Local prebuilt CIRCT/MLIR/LLVM installation (gitignored) |

## Build, Run & Test

Prerequisites: CMake >= 3.20, Ninja, C++17 compiler, and a prebuilt CIRCT
installation at `tools/circt/` (override via `-DCIRCT_ROOT=/path/to/circt`).
GoogleTest is discovered via `find_package(GTest)` with automatic
`FetchContent` fallback; Verilator difftest and Doxygen docs are enabled
automatically when `verilator` / `doxygen` are installed.

```bash
# Configure and build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build

# Run all CTest suites (CLI smoke + GoogleTest unit tests + Verilator difftests)
ctest --test-dir build --output-on-failure

# Run the CLI directly
./build/zsim test/Comb/top.mlir --dump --set a=1 --set b=0
```

### API Documentation (Doxygen)

Doxygen uses this `README.md` as its HTML landing page and extracts `///` API
documentation from `include/`, `lib/`, and `src/`:

```bash
cmake --build build --target docs
# Open build/docs/html/index.html
```

## Testing Tiers

1. **Unit tests (`unittests/`)**: GoogleTest suites covering all `comb` ops
   (signed/unsigned, shifts, div-by-zero), `seq` registers (`firreg`,
   `compreg`, `compreg.ce`, async/sync reset, multi-clock/derived clock), and
   fail-fast error paths.
2. **Dialect IR fixtures (`test/Comb/`, `test/Seq/`)**: Hand-written minimal
   `.mlir` circuits that exercise specific CIRCT ops deterministically.
3. **Integration & Verilator difftest (`integration_test/`)**: Verilog designs
   under `integration_test/rtl/` are lowered at build time via `circt-verilog`
   into `build/generated_mlir/` (no generated `.mlir` files are committed) and
   verified lock-step against Verilator on every half-cycle.

## Coding Standards & Tooling

This project aligns with `llvm/circt` tooling and C++ conventions (see
`AGENTS.md` for full details):

- **Compiler flags**: `-std=c++17 -Wall -Wextra -fno-rtti -fno-exceptions` with
  zero warnings; errors use `llvm::Error` / `llvm::Expected`, output uses
  `llvm::raw_ostream` (no `<iostream>`).
- **Formatting**: `.clang-format` (`BasedOnStyle: LLVM`, 2-space indent,
  80-column limit, LF) enforced by `.github/workflows/ci.yml`:
  ```bash
  cmake --build build --target format
  cmake --build build --target format-check
  ```
- **Static analysis**: `.clang-tidy` tracks `llvm/circt/.clang-tidy` (including
  `llvm-header-guard` and MLIR `camelBack` naming):
  ```bash
  cmake --build build --target tidy
  ```
