# CONTEXT.md — Live Workspace State & Active Sprint Contract

> **File Separation Rule:** Static engineering standards, GPLv3 clean-room policy, ANSI C89 / C++20 FFI discipline, and repo topology live in [AGENTS.md](./AGENTS.md) and [GEMINI.md](./GEMINI.md). This file (`CONTEXT.md`) tracks **only** the verified baseline state, active sprint authority files, exact on-disk path reconciliation, locked invariants, and post-sprint refresh rules.
> **Master Source Tree:** All shared code lives flat inside `~/omnivault/omnivault/` and exports downstream via `./export_>_<repo>.sh` / `./sync_and_build_all.sh`.

---

<current_state>
## 1. Verified Baseline State (Locked — 57/57 Upgrade Gates Green — Do Not Regress)

- **Layer 0 `arch-utils` (Gen 2 + Gen 2b + `ccc_pp` / `ccc_c` / `ccc_xs`):**
  - Pure ANSI C89 foundation (`libarchutils.a` 1.5M / `libarchutils.so` 944K / `arch-utils` 980K), 0 external libs, **0 `perlz_*` symbols**, **0 `libdl`**, and **0 `pthread` `DT_NEEDED`** (including when `ARCH_UTILS_EMBED_PERLZ` is enabled).
  - Locked Gen 2 / Gen 2b primitives in `omnivault/`: `utility_arena`, `utility_slice`, `utility_lexer` (72B LP64 token ABI), `utility_expression` (24B LP64 result ABI), `utility_regex` (280B LP64 match ABI, Pike VM, 1M step cap), `utility_diff`, `utility_interner`, `utility_symbol_table`, `utility_diagnostic`, `utility_scanner`.
  - Clean-room ANSI C89 compiler toolchain modules (33/33 PASS in `omnivault/proof_ccc_pp_c89_xs.txt`):
    - **`ccc_pp`:** `utility_preproc_scanner.{h,c}`, `utility_preproc_macros.{h,c}`, `utility_preproc_engine.{h,c}` (`[PP-01]`..`[PP-10]`, Prosser blue-painting, `#`/`##`, `#if`, `#include` cycle cap 64, `#line`, macro bomb token cap).
    - **`ccc_c`:** `utility_c89_tokens.{h,c}`, `utility_c89_types.{h,c}`, `utility_c89_parser.{h,c}` (`[C89-01]`..`[C89-09]`, typedef lexer hack, spiral declarators, strict C89 block rule, LP64 `sizeof`/`offsetof` parity, ICE folding, self-parse via `_build_verify/ccc_c89_sysinc/`).
    - **`ccc_xs`:** `utility_xs_typemap.{h,c}`, `utility_xs_parser.{h,c}`, `utility_xs_emitter.{h,c}` (`[XS-01]`..`[XS-06]`, `[NEG-01]`..`[NEG-04]`, declarative typemaps, `--static-symbol`, strict Perl 5 XS ban guardrails).
  - `utility_tls13.c` and `utility_tls13.h`: **STRICTLY UNTOUCHED** (SHA-256 verified against `_build_verify/tls13_baseline.sha256`).
  - `Makefile.arch-utils` `audit-layer0`, `audit-footprint` (`192B` data + `40B` bss across embedded `perlz`, 0 duplicated tables >=256B), and `test-arch-utils-perlz` all green.
- **Layer 1 `omnivault`:**
  - 62 registered applets (exact **53 vs 53** symmetrical two-column build in `omni_build_columns.sh`, `_install/bin/omnivault` 1.4M, zero `libdl`), built-in `arch-utils` & `perlz` (applet #61) dispatch.
  - C++20 FFI ABI lock (`omnivault_guard.{h,cc}` / `test_omni_ffi_guard.cc` PASS) covering Layer 0, `perlz_api_abi.h`, and Tier 3 `perlz_xs_interface.h` (`perlz_xs_fn_t` = 24B LP64, `perlz_xs_module_desc_t` = 56B LP64).
- **Unified `perlz` Core & 3-Stage XS (24/24 PASS in `omnivault/proof_perlz_miniperl_xs.txt`):**
  - Single canonical multi-threaded micro-Perl core (`libperlz.a` 1.8M / `libperlz.so` 1.2M, hidden-visibility `PERLZ_API`, 68/68 `test-perlz-release` + C89/C++20 ABI litmus triple-green `-O2`/ASan/TSan, zero `libdl`).
  - New unified modules: `perlz_xs_interface.h`, `perlz_xs_registry.{h,c}`, `perlz_core_builtins.{h,c}`, `perlz_dynaloader_posix.{h,c}` (Stage-2 ONLY), `perlz_entry_miniperl.c`, `perlz_entry_staticxs.c`, `perlz_entry_fullperl.c`.
  - Pure-Perl clean-room stdlib under `omnivault/lib/perlz/`: `strict.pm`, `warnings.pm`, `Exporter.pm`, `Carp.pm`, `DynaLoader.pm`, `Text/ParseWords.pm`, `Getopt/Long.pm`, `File/Find.pm`.
  - **Stage-1 `miniperl`** (523K `-O3`, 1.5M static fallback, zero `libdl`): `[MP-01]`..`[MP-07]` PASS (`-O3`, `gcc -static`, `ASan+UBSan`).
  - **Stage-1.5 `perlz-static-xs`** (528K `-O3`, 1.5M static fallback, zero `libdl`): `[XS15-01]`..`[XS15-04]` PASS (`FastMath.xs` + `SliceCodec.xs`, 2-thread TSan 100/100 runs, 0 races).
  - **Stage-2 Full `perlz` + `DynaLoader`** (544K `-O3`, `-Wl,--export-dynamic -ldl`, `RTLD_NOW | RTLD_LOCAL` ONLY): `[DL-01]`..`[DL-04]`, `[THR-01]` (2-thread TSan 100/100 runs, 0 races), `[NEG-05]`..`[NEG-09]` PASS.
  - **Static Toolchain Note:** Static gates verified with `gcc -static` (`PASS (GCC_STATIC_FALLBACK; MUSL_PENDING_LOCAL)`) as `musl-gcc` is absent in this cloud container; re-run `make musl-all` locally on Debian/Kali with `musl-tools` installed for final static `musl` confirmation.
- **Combined Proof & Walkthrough Artifacts (Plain Text, Zero JSON):**
  - `omnivault/proof_ccc_pp_c89_xs.txt` (33/33 PASS)
  - `omnivault/proof_perlz_miniperl_xs.txt` (24/24 PASS)
  - `omnivault/proof_upgrade_summary.txt` (57/57 PASS, `OVERALL: PASS`)
  - `omnivault/omnivault-arch-utils-ccc_pp-ccc_c-ccc_xs-perlz-walkthrough.txt` (full architecture, file map, locks, & verification command reference)
</current_state>

---

<active_sprint>
## 2. Active Sprint

**IDLE — Awaiting next sprint specification.**
(Phases 0–6 of the Layer 0 `ccc_pp`/`ccc_c`/`ccc_xs` + `perlz` Stage-1/1.5/2 upgrade sprint completed with 57/57 gates passing in `omnivault/proof_upgrade_summary.txt`.)
</active_sprint>

---

<safety_and_gates>
## 3. Hard Linkage & Proof Invariants

| Artifact | `libdl` Allowed? | `-pthread` Allowed? |
| :--- | :--- | :--- |
| `libarchutils.a` / `libarchutils.so` | **NO** | **NO** |
| `libperlz.a` / `libperlz.so` | **NO** | Runtime worker threads only |
| `miniperl` (Stage 1) | **NO** | **NO** (single-thread build) |
| `perlz-static-xs` (Stage 1.5) | **NO** | 2-thread TSan test harness only |
| `arch-utils` / `omnivault` (applet #61) | **NO** | Embedded `perlz` objects only |
| `perlz` (Stage 2 binary ONLY) | **YES** (`RTLD_NOW \| RTLD_LOCAL` + `-Wl,--export-dynamic`) | 2-thread TSan test harness only |

- **Authoritative Guardrails:** `omnivault/perl5_pitfalls.txt`, `AGENTS.md` Sections 3–4, and `Makefile.arch-utils` (`audit-layer0`, `audit-footprint`).
- **Temporary Verification Workspace:** `omnivault/_build_verify/` (leave top-level repo root spotless; never run `git push`).
</safety_and_gates>

---

<possible_next_steps>
## 4. Possible Things To Do Next (Prioritized Roadmap Options)

Pick any of these tracks for the next sprint:

1. **Local Static `musl` Finalization & 8-Repo Downstream Export Sync:**
   - On Debian/Kali host with `musl-tools`, run `make -f Makefile.arch-utils musl-all`, `make -f Makefile.perlz musl-all test-perlz-musl`, and replace the `GCC_STATIC_FALLBACK; MUSL_PENDING_LOCAL` proof tag with live static `musl` confirmation.
   - Update `export_>_arch-utils.sh`, `export_>_perlz.sh`, and `export_>_ccc.sh` to copy the new `utility_preproc_*`, `utility_c89_*`, `utility_xs_*`, `perlz_xs_*`, `perlz_core_builtins.*`, `perlz_dynaloader_posix.*`, `perlz_entry_*`, and `lib/perlz/*.pm` files downstream, then run `./sync_and_build_all.sh` (all 8/8 repos green).
2. **First-Class Makefile & CLI Wiring (`Makefile.ccc` & `Makefile.perlz`):**
   - Promote the verified `_build_verify/` CLI drivers into first-class staged binaries under `_install/bin/`: `ccc_pp` (`ccc_c -E`), `ccc_c`, `ccc_xs` in `Makefile.ccc`, and `miniperl`, `perlz-static-xs`, and Stage-2 `perlz` (with `lib/perlz/` install rules) in `Makefile.perlz`.
   - Migrate the Phase 1–6 verification tests from `_build_verify/` into `ztestsuite/` with `make test-*` targets so every future sprint runs them automatically.
3. **`ccc` IR, Codegen & Remaining Language Frontends:**
   - Build `ccc_ir` (arena-allocated 3-address / SSA-friendly IR + constant folding / DCE / copy-prop passes) fed directly from `utility_c89_parser`.
   - Build `ccc_codegen` + `ccc-archgate` targeting SysV AMD64 (`.s` / ELF64 `.o` first, then `aarch64` / `riscv64`), and wire full lowering for `ccc_cc`, `ccc_java`, `ccc_fortran`, `ccc_go`, `ccc_rust`, `ccc_zig`, `ccc_ada`, and `ccc_cobol`.
4. **`omniash` (`sh`) — Pure ANSI C89 POSIX Shell:**
   - Implement clean-room POSIX shell on Layer 0 (`utility_arena`, `utility_slice`, `utility_scanner`, `utility_lexer`) wired into `arch-utils` behind `#ifdef ARCH_UTILS_EMBED_OMNIASH` (single-threaded `fork`/`exec`/`pipe`, zero `-pthread`, `OMNIASH_EMBED_OBJS` audited in `Makefile.arch-utils`, `volatile sig_atomic_t` signal handlers only).
5. **Expand Clean-Room `perlz` Stdlib & Tier 3 XS Ecosystem:**
   - Add pure-Perl modules commonly required by GNU/Linux build systems (`File::Spec`, `File::Basename`, `File::Path`, `File::Copy`, `Cwd`, `List::Util`, `Scalar::Util`, `Data::Dumper`) under `omnivault/lib/perlz/`.
   - Wrap existing Layer 0 engines (TLS 1.3 read-only client, Zstd/XZ/Deflate, Keccak/SHA-256, tri-pkg version compare) as clean-room Tier 3 XS modules generated by `ccc_xs` so both Stage-1.5 static and Stage-2 dynamic `perlz` scripts can call them cleanly.
6. **README & Documentation Sync:**
   - Update `README.md`, `CARCH_UTILS_README.md`, `CPERLZ_README.md`, `CCC_README.md`, `docs/ABI.md`, and `docs/API.md` with the new `ccc_pp`/`ccc_c`/`ccc_xs` toolchain, Tier 3 `perlz_xs_interface.h` ABI, and Stage-1/1.5/2 `perlz` usage examples.
</possible_next_steps>
