# CONTEXT.md — Live Workspace State & Active Sprint Contract

> **File Separation Rule:** Static engineering standards, GPLv3 clean-room policy, ANSI C89 / C++20 FFI discipline, and repo topology live in [AGENTS.md](./AGENTS.md) and [GEMINI.md](./GEMINI.md). This file (`CONTEXT.md`) tracks **only** the verified baseline state, active sprint authority files, exact on-disk path reconciliation, locked invariants, and post-sprint refresh rules.
> **Master Source Tree:** All shared code lives flat inside `~/omnivault/omnivault/` and exports downstream via `./export_>_<repo>.sh` / `./sync_and_build_all.sh`.

---

<current_state>
## 1. Verified Baseline State (Locked — All 8/8 Repos Green — Do Not Regress)

- **Layer 0 `arch-utils` (Gen 2 + Gen 2b):**
  - Pure ANSI C89 foundation (`libarchutils.a` / `libarchutils.so`), 0 external libs, **0 `perlz_*` symbols**, **0 `libdl`**, and **0 `pthread` `DT_NEEDED`** (including when `ARCH_UTILS_EMBED_PERLZ` is enabled).
  - Existing locked primitives in `omnivault/`: `utility_arena`, `utility_slice`, `utility_lexer` (72-byte LP64 token ABI), `utility_expression` (24-byte LP64 result ABI), `utility_regex` (280-byte LP64 match ABI, Pike VM, 1M step cap), `utility_diff`, `utility_interner`, `utility_symbol_table`, `utility_diagnostic`, `utility_scanner` (66/66 Gen 2b tests).
  - `utility_tls13.c` and `utility_tls13.h`: **STRICTLY UNTOUCHED** (SHA-256 baseline verified before and after every sprint).
  - `Makefile.arch-utils` `audit-layer0` and `audit-footprint` active and passing (`232B` total writable `data+bss` across embedded `perlz`).
- **Layer 1 `omnivault`:**
  - 62 registered applets (exact 52 vs 52 symmetrical two-column build), built-in `arch-utils` & `perlz` (applet #61) dispatch, C++20 FFI ABI lock (`omnivault_guard.{h,cc}` / `test_omni_ffi_guard.cc`).
- **`perlz` v1.0.0:**
  - Multi-threaded micro-Perl runtime (68/68 triple-green `-O3`, ASan/UBSan, TSan + static `musl`), Tier 3 C89 ABI (`perlz_api_abi.h`), `perlz.hpp`, static `.pm` linking, Layer 0 virtual modules, O(1) `bless` dispatch.
  - Module search path security locked in `perlz_command.c`: honors `-I` and `PERLZ_PATH`, respects `--no-env`, and **never** appends implicit `.` to `@INC`.
- **`ccc` v1.0.0:**
  - 10 language frontends (`ccc_main.c`, `compiler_frontend.{h,c}`, `compiler_ccc_xs.{h,c}`), with **`ccc_xs`** working end-to-end (14/14 tests + live 2-thread `perlz` proof).
- **Spec Promotion:**
  - `perl5_pitfalls.txt` removed from `zlast-text-file-dev-clobber/` and promoted to `omnivault/perl5_pitfalls.txt` with Sections 12–17 (clean-room XS, `ccc_xs`, `miniperl`, and `DynaLoader` countermeasures) and negative gates `[NEG-01]`–`[NEG-09]`.
</current_state>

---

<active_sprint>
## 2. Active Sprint — Authoritative Four-File Specification Pack

The active unattended sprint upgrades Layer 0 `arch-utils` with a complete clean-room ANSI C89 preprocessor (`ccc_pp`), C89 frontend (`ccc_c`), and C89-backed XS translator (`ccc_xs`), and upgrades embedded `perlz` to full Stage-1 `miniperl` parity, Stage-1.5 static XS, and Stage-2 full `perlz` + `DynaLoader`.

Read all four specification files inside `omnivault/` in exact authority order before editing any code:

1. `omnivault/perl5_pitfalls.txt` — Hard architectural bans & negative tests `[NEG-01]`..`[NEG-09]`.
2. `omnivault/arch-utils_pp_c89_xs_upgrade_spec.txt` — Technical spec for `ccc_pp`, `ccc_c`, and `ccc_xs` (`[PP-*]`, `[C89-*]`, `[XS-*]`).
3. `omnivault/perlz_standard_full_miniperl_xs_spec.txt` — Technical spec for Stage-1 `miniperl`, Stage-1.5 static XS, Stage-2 `DynaLoader`, and `perlz_xs_interface.h` (`[MP-*]`, `[XS15-*]`, `[DL-*]`, `[THR-*]`).
4. `omnivault/arch-utils_perlz_upgrade_implementation_spec_plan.txt` — Execution order, exact module names, linkage matrix, sanitizer rules, and plain-text `proof_*.txt` verification gates.

**Conflict Precedence:** `omnivault/perl5_pitfalls.txt`, `AGENTS.md` Sections 3–4, and `Makefile.arch-utils` (`audit-layer0`, `audit-footprint`) override all other instructions.

### On-Disk Path & Filename Reconciliation (Read Before Editing)
The four spec files use logical shorthand for a few existing modules and directories. Always bind to the **actual flat-tree master files** in `~/omnivault/omnivault/` (zero nested `src/` or `include/` source subdirectories; export downstream via `./export_>_<repo>.sh`):

| Spec Reference | Actual On-Disk Master File (`~/omnivault/omnivault/`) |
| :--- | :--- |
| `utility_intern` | `utility_interner.{h,c}` |
| `utility_symtab` | `utility_symbol_table.{h,c}` |
| `utility_diag` | `utility_diagnostic.{h,c}` |
| `utility_scan` | `utility_scanner.{h,c}` |
| `utility_expr` | `utility_expression.{h,c}` |
| `omni_guard.h` | `omnivault_guard.{h,cc}` |
| `perlz_cli.c` | `perlz_command.c` |
| `arch-utils/include/` & `arch-utils/src/` | Flat master tree `omnivault/` (exported to `~/arch-utils/arch-utils/`, `~/perlz/perlz/`, `~/ccc/ccc/`) |
| `arch-utils-safe-guards.txt` | Enforced via `AGENTS.md` Section 4 & `Makefile.arch-utils` (`audit-layer0`, `audit-footprint`) |
</active_sprint>

---

<sprint_phases>
## 3. Strict Phase Order & Non-Negotiable Module Naming

Execute strictly in sequence; do **not** start Phase $N+1$ until Phase $N$ compiles with zero warnings and passes 100% of its gates:

1. **Phase 0 (Pre-Flight Lock):** Record `utility_tls13.{c,h}` SHA-256 baseline to `_build_verify/tls13_baseline.sha256`, verify `audit-layer0` / `audit-footprint` and Layer 0 ABI sizes (`72` / `24` / `280`), and lock `perlz_xs_interface.h`.
2. **Phase 1 (`ccc_pp`):** `utility_preproc_scanner.{h,c}`, `utility_preproc_macros.{h,c}`, `utility_preproc_engine.{h,c}` + `ccc_pp` CLI wrapper.
3. **Phase 2 (`ccc_c`):** `utility_c89_tokens.{h,c}`, `utility_c89_types.{h,c}`, `utility_c89_parser.{h,c}` + `ccc_c` CLI wrapper.
4. **Phase 3 (`ccc_xs`):** `utility_xs_parser.{h,c}`, `utility_xs_typemap.{h,c}`, `utility_xs_emitter.{h,c}` + `ccc_xs` CLI wrapper.
5. **Phase 4 (`perlz` Stage-1 `miniperl`):** `perlz_value_core`, `perlz_containers`, `perlz_source_lexer`, `perlz_syntax_parser`, `perlz_bytecode_compiler`, `perlz_runtime_engine`, `perlz_core_builtins`, `perlz_posix_filesys`, `perlz_module_loader`, `perlz_xs_registry`, `perlz_cli_driver`, `perlz_entry_miniperl` + pure-Perl stdlib (`strict`, `warnings`, `Exporter`, `Carp`, `Text::ParseWords`, `Getopt::Long`, `File::Find`) + `ConfigGen` test.
6. **Phase 5 (`perlz` Stage-1.5 Static XS):** `perlz_entry_staticxs` + `FastMath.xs` / `SliceCodec.xs` compiled via `ccc_xs --static-symbol=perlz_xs_mod_<Mod>_desc_v1` + 2-thread TSan proof.
7. **Phase 6 (`perlz` Stage-2 Full `perlz` + `DynaLoader` & Ecosystem Sync):** `perlz_dynaloader_posix`, `perlz_entry_fullperl`, `DynaLoader.pm` (`RTLD_NOW | RTLD_LOCAL` only) + `ARCH_UTILS_EMBED_PERLZ=1` / `omnivault` applet #61 / `omnivault_guard.h` `static_assert` verification + `./sync_and_build_all.sh` check.

**Naming Law:** All new modules reside flat in `omnivault/` (exported to Layer 0 `arch-utils` / `perlz` / `ccc`) with medium-length, full-word names (`utility_<domain>_<role>.{c,h}` and `perlz_<domain>_<role>.{c,h}`). Cryptic short names (`pp.c`, `lex.c`, `vm.c`, `xs.c`, `dl.c`, `rt.c`, `op.c`) are forbidden.
</sprint_phases>

---

<safety_and_gates>
## 4. Hard Linkage, Sanitizer Matrix & Proof Rules

| Artifact | `libdl` Allowed? | `-pthread` Allowed? |
| :--- | :--- | :--- |
| `libarchutils.a` / `libarchutils.so` | **NO** | **NO** |
| `miniperl` (Stage 1) | **NO** | **NO** |
| `perlz-static-xs` (Stage 1.5) | **NO** | **NO** |
| `omnivault` (applet #61) | **NO** | **NO** |
| `perlz` (Stage 2 binary ONLY) | **YES** (`RTLD_NOW \| RTLD_LOCAL`) | **NO** (2-thread TSan test harness only) |

- **Build Matrix:** Strict ANSI C89 (`-std=c89 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`), static `musl-gcc`, `-O3`, ASan + UBSan (`detect_leaks=1:halt_on_error=1`), and 2-thread TSan on `perlz` (test binary only).
- **Proof Format:** Plain text line-by-line (`PASS|FAIL <GATE_ID> <detail>`) — **zero JSON** — written in `omnivault/` to:
  - `proof_ccc_pp_c89_xs.txt`
  - `proof_perlz_miniperl_xs.txt`
  - `proof_upgrade_summary.txt`
- **Stop & Git Rules:** Max 5 targeted fix attempts on a single failing gate before halting cleanly with diagnostics. Never run `git push`; leave the workspace clean outside `_build_verify/` for human review.
</safety_and_gates>

---

<refresh_rule>
## 5. Agent Post-Sprint Refresh Rule (Update `CONTEXT.md` on Completion)

When all gates across Phases 0–6 pass (`OVERALL: PASS` in `proof_upgrade_summary.txt`):
1. Move completed Phases 1–6 modules and verified binary sizes into **Section 1 (Verified Baseline State)**.
2. Record final gate totals (`proof_ccc_pp_c89_xs.txt` and `proof_perlz_miniperl_xs.txt` counts) and confirm `utility_tls13.{c,h}` SHA-256 parity.
3. Clear **Section 2** to `IDLE — Awaiting next sprint specification` so the next session starts from an exact, clean snapshot.
</refresh_rule>

---

<deferred_roadmap>
## 6. Deferred Post-Sprint Roadmap (Out of Scope for Active Sprint)

Do **not** begin these until Phases 0–6 reach `OVERALL: PASS` and a new sprint is requested:
- **`ccc` Backend & Remaining Frontends:** `ccc_ir` (shared arena-allocated 3-address / SSA-friendly IR + opt passes), `ccc_codegen` + `ccc-archgate` (SysV AMD64 `.s`/ELF64 `.o`, then `aarch64`/`riscv64`), and full lowering for `ccc_cc`, `ccc_java`/`ccc_gcj`, `ccc_fortran`, `ccc_go`, `ccc_rust`, `ccc_zig`, `ccc_ada`, `ccc_cobol`.
- **`omniash` (`sh`) — Pure ANSI C89 POSIX Shell:** Built on Layer 0, wired into `arch-utils` behind `#ifdef ARCH_UTILS_EMBED_OMNIASH` (single-threaded `fork`/`exec`/`pipe`, zero `-pthread`, `OMNIASH_EMBED_OBJS` audited in `Makefile.arch-utils`, `volatile sig_atomic_t` signal handlers only).
</deferred_roadmap>
