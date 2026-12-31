# <img src="./docs/ccc-tiny-icon.svg" width="32" height="32" align="absmiddle" alt="CCC" /> ccc — Clean C89 Compiler Collection

[![Version: v1.0.0](https://img.shields.io/badge/Version-v1.0.0-06b6d4?style=flat-square&labelColor=072636)](#architecture)
[![Libc: musl static](https://img.shields.io/badge/Libc-musl%20static-06b6d4?style=flat-square&labelColor=072636)](https://musl.libc.org/)
[![Standard: ANSI C89 / C90](https://img.shields.io/badge/Standard-ANSI%20C89%20%2F%20C90-06b6d4?style=flat-square&labelColor=072636)](https://en.wikipedia.org/wiki/ANSI_C)
[![Dependencies: Zero](https://img.shields.io/badge/Dependencies-Zero-06b6d4?style=flat-square&labelColor=072636)](#quick-build--verification)
[![License: GPLv3 Platinum Shield](https://img.shields.io/badge/License-GPLv3%20Platinum%20Shield-06b6d4?style=flat-square&labelColor=072636)](https://www.gnu.org/licenses/gpl-3.0)

**High-grade clean-room GNU GPLv3 Platinum Shield compiler collection and bare-metal rescue toolchain.**  
Pure ANSI C89 Layer 0 (`arch-utils`) foundation · Optional C++20 FFI optimization tier · Standalone & `arch-utils` subcommands (`ccc_c`, `ccc_cc`, `ccc_java`, `ccc_fortran`, `ccc_go`, `ccc_rust`, `ccc_zig`, `ccc_ada`, `ccc_cobol`, `ccc_xs`)

---

## Project Overview

`ccc` (**Clean C89 Compiler Collection**) is a clean-room GNU GPLv3 systems compiler suite built directly on top of Omnivault's locked Layer 0 **`arch-utils`** foundation (`libarchutils.a`).

Development is actively underway on lexing and parsing **`.c` (`ccc_c`)**, **`.cc` (`ccc_cc`)**, **`.java` (`ccc_java`)**, **`.f90` (`ccc_fortran`)**, **`.go` (`ccc_go`)**, **`.rs` (`ccc_rust`)**, **`.zig` (`ccc_zig`)**, **`.adb` (`ccc_ada`)**, and **`.cob` (`ccc_cobol`)** source files directly atop `arch-utils`'s strict ANSI C89 `utility_lexer`, `utility_expr`, `utility_slice`, `utility_arena`, `utility_hashtable`, `utility_state`, and `utility_security` engines—exercising Layer 0 under real multi-language compiler workloads while building toward a self-hosted, zero-dependency toolchain.

`ccc` is part of a unified lineage of clean-room C89 systems software built and maintained by the author:

* **`busybox_apt`** (C89, GPLv2) — Native BusyBox APT package manager applet.
* **`busybox_pacman`** (C89, GPLv2) — Native BusyBox Pacman package manager applet.
* **`runepkg`** (C89 / C++20 FFI, GPLv3) — Bare-metal Debian-ecosystem tooling and rescue package manager.
* **`util_dvf`** (C89, GPLv3) — Clean-room RPM/Fedora package tooling.
* **`pacfiend`** (C89 / C++20 FFI, GPLv3) — Clean-room Arch Linux package manager and root-capable `crackpkg` package builder.
* **`echelon`** (C89 / C++20, GPLv3) — Sovereign `/init` PID 1 supervisor with DAG scheduling and fault-tolerant A/B shared-memory recovery.
* **`arch-utils`** & **`omnivault`** (C89 / C++20 FFI, GPLv3) — Zero-dependency Layer 0 systems foundation and unified multi-call userland.

---

## Purpose, GPLv3 Platinum Shield & Rescue-First Philosophy

Modern compiler toolchains are massive, fragile to bootstrap, and tightly coupled to host libraries that are often the first things broken during a bare-metal Linux failure. `ccc` is engineered around four core principles:

1. **GPLv3 Platinum Shield:** Written 100% clean-room from first principles under the GNU General Public License v3—zero proprietary blobs, zero external library bloat, and full source freedom against lock-in (Tivoization).
2. **Built Directly on Layer 0 `arch-utils`:** Rather than duplicating lexers, arenas, hash tables, or security guards, `ccc` links `libarchutils.a` directly and exposes its compiler frontends as first-class `arch-utils` subcommands (`ccc_c`, `ccc_cc`, `ccc_java`, `ccc_fortran`, `ccc_go`, `ccc_rust`, `ccc_zig`, `ccc_ada`, `ccc_cobol`).
3. **Compiler-Assisted Linux System Rescue (`utility_psychic` Synergy):** Combining a self-hosted, zero-dependency compiler with `arch-utils` (`utility_psychic` / `doctor`, ELF/SONAME auditing, and tri-distro package primitives) enables rescue tooling capable of diagnosing, patching, recompiling, and repairing broken Linux userlands, linkers, and critical binaries right from a bare-metal recovery environment.
4. **Multi-Language Heritage (`ccc_java`, `ccc_fortran`, `ccc_go`, `ccc_rust`, `ccc_zig`, `ccc_ada`, `ccc_cobol`):** Alongside clean C and C++, `ccc` resurrects ahead-of-time native Java (`ccc_java`, inspired by classic GNU `gcj`), scientific Fortran (`ccc_fortran`), Go (`ccc_go`), Rust (`ccc_rust`), Zig (`ccc_zig`), Ada (`ccc_ada`), and COBOL (`ccc_cobol`) under one unified Layer 0 engine.

---

## Architecture

### 1. `arch-utils` Subcommands & Multi-Call Frontends
`ccc` is architected as a modular compiler collection sharing a single Layer 0 frontend/runtime floor, invocable either standalone or as `arch-utils` subcommands:

* **`ccc_c`** — Clean ANSI C89/C compiler frontend and driver (`ccc_pp` preprocessor, recursive-descent parser, flat 3-address IR, and direct assembly/ELF64 codegen).
* **`ccc_cc`** — C++20 compiler frontend and driver engineered around strict C89 <-> C++ `extern "C"` FFI ABI discipline (`-fno-exceptions`, `-fno-rtti`).
* **`ccc_java`** — Clean-room resurrection of classic GNU Java (`gcj`, also aliased as `ccc_gcj`) for ahead-of-time native compilation.
* **`ccc_fortran`** — Fortran 90+ scientific computing frontend (`!` comments, `PROGRAM`, `MODULE`, `USE`, `SUBROUTINE`, `FUNCTION`, `TYPE`).
* **`ccc_go`** — Go systems & concurrency frontend (`package`, `import`, `type`, `func`, method receivers).
* **`ccc_rust`** — Rust systems frontend (`mod`, `use`, `struct`, `enum`, `trait`, `impl`, `fn`, `extern "C"` FFI).
* **`ccc_zig`** — Zig bare-metal C-interop frontend (`@import`, `struct`/`enum`/`union`, `pub`/`export`/`extern fn`).
* **`ccc_ada`** — Ada / GNAT high-reliability systems frontend (`--` comments, `with`, `package`, `procedure`, `function`, `type`, `task`).
* **`ccc_cobol`** — COBOL divisions & procedures frontend (`*>` comments, `DIVISION`, `PROGRAM-ID`, `SECTION`).
* **`ccc_xs`** — Clean-room Perl `.xs` parser & ANSI C89 Tier 3 `perlz_api_abi.h` binding generator (`--lex`, `--parse`, `--emit-c`).
* **`ccc-archgate`** — Architecture-neutral live gatekeeper (zero config files, zero drifting host registries) that activates swappable target ABI, alignment, endianness, and sysroot profiles cleanly mid-build.

### 2. Direct Layer 0 (`libarchutils.a`) Reuse Matrix
`ccc` delegates foundational systems work directly to the locked, strict ANSI C89 `arch-utils` foundation:

* **`utility_lexer` & `utility_expr`:** Raw source scanning, exact `line:col` spans, comments/literals/operators, and `#if` constant expression evaluation.
* **`utility_slice` & `utility_arena`:** Zero-copy source slices and 3-tier monotonic/resettable arena lifetimes (`sym_arena`, `ast_arena`, and per-function `ir_arena`).
* **`utility_hashtable`:** String interning, macro tables, scoped typedef/symbol tables, and label resolution.
* **`utility_state` & `utility_security`:** Closed-set FSM guards across translation phases, `-I` / `#include` path confinement, overflow-checked offset/size arithmetic, and macro/recursion bomb caps.
* **`utility_psychic` & `utility_defensive`:** ELF/SONAME inspection, sysroot integrity auditing, and compiler-assisted rescue diagnostics.

### 3. Flat Source Layout & C++20 FFI Optimization Tier
Following the exact engineering standard of `omnivault` and `arch-utils`:

* **Strict C89 Core (`STATIC=1`):** Compiled against `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef` with zero external runtime dependencies, targeting static `musl` for bare-metal rescue portability.
* **Optional C++20 FFI Tier (`all`):** High-level optimization passes, interprocedural analysis, and multi-target orchestration implemented across a strict `extern "C"` ABI boundary (`-std=c++20 -fno-exceptions -fno-rtti`).

---

## <img src="./docs/ccc-tiny-icon.svg" width="32" height="32" align="absmiddle" alt="CCC" /> Quick Build & Verification

### Host System Requirements (Debian / Kali)
Run inside `ccc/` before building (each dependency script automatically runs `./version.sh` to verify your host toolchain):

```bash
cd ccc

./basic_depends.sh    # Standard GNU/Linux GCC toolchain + core build tools
./clang_depends.sh    # Optional: Clang / LLVM + lld toolchain
./musl_depends.sh     # Optional: Static musl libc (musl-gcc) toolchain
./version.sh          # Check host toolchain & C89/C++20 compiler sanity
```

### Build & Test
```bash
make clean-all
make all            # Builds libarchutils.a, libarchutils.so, arch-utils (+ ccc driver)
make audit-layer0   # Verifies zero external libs & zero extern global leaks
make test-lexer     # Runs Layer 0 utility_lexer verification suite (356 checks)
make test-expr      # Runs Layer 0 utility_expr verification suite (938 checks)
make test-layer0    # Runs Layer 0 core test suite (29 tests)
make STATIC=1 all   # Static musl bare-metal build
```

---

## <img src="./docs/ccc-tiny-icon.svg" width="32" height="32" align="absmiddle" alt="CCC" /> Usage

![ccc CLI Usage](./docs/ccc-usage-logo.svg)

```bash
# Show version banner or help
ccc --version
ccc --help

# Parse or lex across all 10 language frontends
ccc ccc_c --parse main.c
ccc ccc_rust --parse lib.rs
ccc ccc_java --lex App.java
ccc ccc_c --eval "1 + 2 * 3"

# Compile clean-room .xs bindings to strict ANSI C89 for perlz Tier 3 ABI
ccc ccc_xs --parse module.xs
ccc ccc_xs --emit-c module.xs -o module_bindings.c
```

---

## ⚡ Binary Autocomplete

A ready-to-source `bashrc` helper is included inside `ccc/` to add `_install/bin` to your `PATH` and enable tab-completion across all 10 `ccc_*` frontends and flags.

```bash
# Instant setup in the current shell (from ccc/)
source ./bashrc

# Persist across new terminals
echo "source $(pwd)/bashrc" >> ~/.bashrc
```

---

## Optimization & Build Pipeline

`ccc` adheres to the same dual-toolchain verification and aggressive optimization pipeline used across `omnivault`:

* **Dual-Toolchain Verification:** Clean builds required under both `gcc` / `musl-gcc` (strict pedantic C89, static linking) and `clang` / `clang++` (`lld`).
* **Link-Time & Interprocedural Optimization:** Cross-language GCC LTO + IPA-PTA and Clang ThinLTO across the C89 / C++20 `extern "C"` boundary.
* **Codegen Hardening & Tuning:** `-fno-exceptions`, `-fno-rtti`, `-fno-semantic-interposition`, `-ffunction-sections`, `-fdata-sections`, and `-fvectorize`.
* **Profile-Guided & Post-Link Passes:** PGO (Profile-Guided Optimization) and LLVM BOLT passes aligned with the `omnivault` master pipeline.

---

## Development Roadmap

* **Phase 1 — Layer 0 Foundation & Multi-Language Lexing/Parsing (Active)**
  * Lexing and parsing `.c` (`ccc_c`), `.cc` (`ccc_cc`), and `.java` (`ccc_gcj`) source files directly atop Layer 0 `utility_lexer`, `utility_expr`, `utility_slice`, and `utility_arena`.
  * Preprocessor (`ccc_pp`) with Blue-paint hide-sets, `#if` constant evaluation, and `#include` path confinement.
* **Phase 2 — `ccc_c` IR, ELF64 Codegen & `ccc-archgate`**
  * Flat 3-address SSA-friendly IR (`ccc_ir`) and direct `x86_64` SysV ABI `.s` / ELF64 `.o` emission (`ccc_codegen`), extensible to `aarch64` and `riscv64`.
  * Wire `ccc_c` and `ccc-archgate` as first-class `arch-utils` subcommands.
* **Phase 3 — `ccc_cc` (C++ Frontend & FFI Optimizer Tier)**
  * Expand `ccc_cc` with strict C89 <-> C++ FFI ABI verification and high-level optimization passes.
* **Phase 4 — `ccc_gcj` (GNU Java AOT Resurrection)**
  * Lower `ccc_gcj` Java ASTs into the shared `ccc_ir` and native ELF64 backend.
* **Phase 5 — Self-Hosting, Rescue Integration & PGO/BOLT**
  * Integrate `ccc` with `utility_psychic` (`doctor`) for compiler-assisted bare-metal Linux system repair.
  * Achieve clean self-hosting builds of `arch-utils` and `ccc` under static `musl` QEMU rescue verification, followed by LTO, PGO, and BOLT tuning.

---

## License

Copyright (C) 2026 Christopher Michko

This program is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version**.

See the [LICENSE](LICENSE) file for the full text.

<img src="./docs/ccc-wide-logo.svg" width="100%" alt="CCC" />
