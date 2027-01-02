# CONTEXT.md — Live Workspace State & Active Sprint Contract

> **File Separation Rule:** Static engineering standards, GPLv3 clean-room policy, ANSI C89 / C++20 FFI discipline, and repo topology live in [AGENTS.md](./AGENTS.md) and [GEMINI.md](./GEMINI.md). This file (`CONTEXT.md`) tracks **only** the verified baseline state, active sprint status, locked invariants, and prioritized next steps.
> **Master Source Tree:** All shared code lives flat inside `~/omnivault/omnivault/` and exports downstream via `'./export_>_<repo>.sh'` (always single-quote the `>` metacharacter in shell) or `./sync_and_build_all.sh`.

---

<current_state>
## 1. Verified Baseline State (Locked — 199/199 Gates Green — Do Not Regress)

- **Co-Equal Layer 0 Dual-Engine Split (`arch-utils` `-Werror` Metal Floor <-> `a-de-regt` `-Wshadow` Language/Regex/Diagnostic Engine + Repo #10 `~/a-de-regt`):**
  - Standalone library & CLI built via `Makefile.a-de-regt` (`_install/lib/liba-de-regt.{a,so}`, `_install/bin/a-de-regt`): 11 hyphenated C89 modules (`a-de-regt_{color,overkill,diag,lexer,regex,precise_lens,xray,stream,tty,pty,prompt}.{h,c}`) + `a-de-regt_main.c` (`stream`, `scan`, `xray`, `wrap`, `prompt`, `--version`, `-h`), zero `ncurses`, zero `-lutil` (pure POSIX `posix_openpt`/`grantpt`/`unlockpt`/`ptsname`), zero `libdl`, zero `pthread` `DT_NEEDED`, zero `libstdc++`, zero `<ctype.h>`, zero `getenv()` inside `liba-de-regt.{a,so}`.
  - Classic GCC `-Werror`/`-Wshadow`/`-Wregex` diagnostic format (`file:line:col: error|warning|note|ok:` + `^~~~` carets, zero ASCII boxes), lowercase white-on-cyan `--version` art on both `arch-utils` (`Layer 0 Metal Floor (-Werror)`) and `a-de-regt` (`A Decent Regex Recker (-Wshadow)`), `c89` CLI alias for `ccc_c` in `compiler_frontend.c`, and C++20 `static_assert` ABI locks in `omnivault_guard.h` (`adr_palette_t` 48B, `adr_diag_entry_t` 192B, `adr_precise_result_t` 248B).
  - Repo #10 standalone export via `'./export_>_a-de-regt.sh'` into `~/a-de-regt/a-de-regt/` importing ONLY minimal `arch-utils` substrate (`utility_{portable,security,slice,arena,lexer,regex}.{h,c}`), verified with `make clean-all && make all audit-aderegt test-aderegt-split && make musl-all` (`[SPLIT-01..22]` 22/22 PASS in `omnivault/proof_aderegt_dual_split.txt`).

- **Layer 0 `arch-utils` (Gen 2 + Gen 2b + Full `ccc_c` Backend + Glue/CDEF/Bridge/Cmd):**
  - Pure ANSI C89 foundation (`_install/lib/libarchutils.a` 1.8M / `libarchutils.so` 1.2M / `arch-utils` 1.1M), 0 external libs, **0 `perlz_*`**, **0 `luaz_*`**, **0 `utility_cdef_direct_call`** in `libarchutils.{a,so}`, **0 `libdl`**, **0 `libstdc++`**, and **0 `pthread` `DT_NEEDED`** on `libarchutils.so` (`audit-layer0` & `audit-footprint` green).
  - Locked Gen 2 / Gen 2b primitives: `utility_arena`, `utility_slice`, `utility_lexer` (72B LP64), `utility_expression` (24B LP64), `utility_regex` (280B LP64 Pike VM, 1M step cap), `utility_diff`, `utility_interner`, `utility_symbol_table`, `utility_diagnostic`, `utility_scanner`, plus Layer 0 Dual-Engine `a-de-regt` (`utility_aderegt_color.{h,c}`, `utility_aderegt_lens.{h,c}`, `arch-utils a-de-regt [scan|stream|-h]`, zero `getenv()`, zero `ncurses`, ABI-locked in `omnivault_guard.h`).
  - Clean-room ANSI C89 compiler stack (frontend 33/33 + backend/glue-link 20/20 PASS in `omnivault/proof_full_ccc_c_backend.txt`):
    - Frontend: `utility_preproc_{scanner,macros,engine}.{h,c}`, `utility_c89_{tokens,types,parser}.{h,c}`, `utility_xs_{typemap,parser,emitter}.{h,c}`.
    - Native x86-64 Backend & Cross-VM Bridge: `utility_ccc_ir.{h,c}` (`sizeof(ccc_ir_inst_t)==64`), `utility_ccc_elf64_writer.{h,c}` (`.text`/`.rodata`/`.data`/`.bss`/`.rela.text`/`.rela.data` `R_X86_64_64` + empty `SHT_PROGBITS` `.note.GNU-stack` NX lock), `utility_ccc_codegen_x64.{h,c}` (SysV AMD64 LP64 6 int regs + SSE2 `xmm0..7` + 16-byte stack alignment + PIE/musl safe), `utility_glue_bridge.{h,c}` (`sizeof(utility_bridge_slot_t)==48`, binary-safe embedded-NUL slice + 64-bit tagged opaque transfer).
    - CLI drivers: `_install/bin/ccc` (346K, `ccc ccc_c --emit-ir` & `-c <in.c> -o <out.o>`), `_install/bin/ccc_glue` (375K, `--compile-ccc`, `--compile-perlz-obj`, `--compile-luaz-obj`, `libdl=0`, `pthread=0`, `libstdc++=0`, static `musl` verified).
    - Stage-2 ONLY pure-C89 direct call dispatcher: `utility_cdef_direct_call.{h,c}` (strictly isolated to `_install/bin/luaz-dynamic`; `memcpy` function-pointer dispatch, zero `libffi`, zero inline asm).
  - `utility_tls13.c` and `utility_tls13.h`: **STRICTLY UNTOUCHED** (SHA-256 verified against `_build_verify/tls13_baseline.sha256`).
- **Layer 1 `omnivault`:**
  - 62 registered applets (exact **58 vs 58** symmetrical two-column build in `omni_build_columns.sh`, `_install/bin/omnivault` 1.7M, `_install/lib/libomnivault.so` 1.8M, zero `libdl`), built-in `arch-utils`, `ccc` (with native `ccc_c -c`/`--emit-ir`), & `perlz` (applet #61) dispatch.
  - C++20 FFI ABI lock (`omnivault_guard.{h,cc}` / `ztestsuite/test_omni_ffi_guard.cc` `[SEC-07]` PASS, compiled WITHOUT `-fno-exceptions`) covering Layer 0, `perlz_api_abi.h`, `perlz_xs_interface.h`, `utility_glue_interface.h`, `luaz_stack_interface.h`, `utility_ccc_ir.h`, and `utility_glue_bridge.h`.
- **Full `perlz` Core, 8 Pure-Perl Stdlib Modules, 3-Stage XS, `FFI::C89` & `Perlz::ExtBuild` (`[FPERLZ-01..08]` PASS):**
  - `libperlz.a` (2.1M) / `libperlz.so` (1.4M, hidden-visibility `PERLZ_API` only, 0 `libdl`, 0 `libstdc++`, 0 `getenv`).
  - Symmetrical binaries: `_install/bin/miniperl` (560K, Stage-1, `libdl=0`), `_install/bin/perlz` (703K, Stage-1/1.5 static-ready, `libdl=0`), `_install/bin/perlz-dynamic` (728K, Stage-2 ONLY, `-DPERLZ_ENABLE_DYNALOADER=1 -ldl -Wl,--export-dynamic`, `libstdc++=0`).
  - Pure-Perl stdlib under `lib/perlz/`: `strict`, `warnings`, `Exporter`, `Carp`, `Text::ParseWords`, `Getopt::Long`, `File::Find`, `FFI::C89`, `Perlz::ExtBuild`, plus Phase 5 additions `File::Spec`, `File::Basename`, `File::Path`, `File::Copy`, `Cwd`, `List::Util`, `Scalar::Util`, `Data::Dumper`.
  - Sanitizer & ABI matrix: `test-perlz-release` 68/68, `test-perlz-asan` 68/68, `test-perlz-tsan` 68/68, `test-perlz-abi` (C89 + C++20 RAII), `test-cdef-extbuild` 17/17, `test-perlz-full` 6/6, and `test-perlz-musl` ALL PASS.
- **Full Clean-Room `luaz` Micro-Lua VM & Stage-2 `luaz-dynamic` (`[FLUAZ-01..08]` PASS):**
  - Modules: `luaz_stack_interface.h`, `luaz_internal.h`, `luaz_value_core.{h,c}`, `luaz_table_store.{h,c}`, `luaz_source_lexer.{h,c}`, `luaz_bytecode_compiler.{h,c}`, `luaz_runtime_engine.{h,c}`, `luaz_core_libraries.{h,c}` (sandboxed `os` & binary-safe `io`), `luaz_coroutine_engine.{h,c}` (zero-`longjmp` cooperative coroutines with deterministic abandoned-coroutine teardown), `luaz_module_loader.{h,c}` (`require()` + `package.loaded`, explicit search paths ONLY, never implicit `.`), `luaz_cdef_bridge.{h,c}`, `luaz.hpp` (header-only C++20 RAII wrapper + `examples/embed_luaz_cc.cc`), `luaz_entry_standalone.c` (`-I`, `--no-env`, `--no-io`, `LUAZ_PATH`), `luaz_dynaloader_posix.{h,c}` (Stage-2 ONLY), `luaz_entry_dynamic.c` (Stage-2 ONLY).
  - Staged artifacts: `_install/lib/libluaz.a` (228K, 0 `getenv`, 0 `libdl`, 0 `libstdc++`), `_install/lib/libluaz.so` (161K), `_install/bin/luaz` (321K, Stage-1/1.5, `libdl=0`, `pthread=0`, `libstdc++=0`), `_install/bin/luaz-dynamic` (362K, Stage-2 ONLY, `-ldl -Wl,--export-dynamic`, `RTLD_NOW | RTLD_LOCAL`, `libstdc++=0`).
  - Verification: `test-luaz` 8/8, `test-luaz-dynamic` 9/9, `test-luaz-full` 3/3 (`-O3` + ASan+UBSan `detect_leaks=1` 0 leaks), `test-luaz-abi` (`g++ -std=c++20`), and `test-luaz-tsan` 100/100 (0 races) ALL PASS.
- **Permanent `ztestsuite/` Regression Targets:**
  - `Makefile.ccc`: `test-ccc-ir`, `test-ccc-x64`, `test-ccc-glink`, `test-ccc-glue`, `test-cmd-dispatch`.
  - `Makefile.perlz`: `test-perlz-full`, `test-cdef-extbuild`, `test-perlz-release`, `test-perlz-asan`, `test-perlz-tsan`, `test-perlz-abi`, `test-perlz-musl`.
  - `Makefile.luaz`: `test-luaz`, `test-luaz-dynamic`, `test-luaz-full`, `test-luaz-abi`, `test-luaz-tsan`.
- **Local Static `musl` Status:** `PASS (MUSL_STATIC_VERIFIED_LOCAL)` via `/usr/bin/musl-gcc` across `Makefile.arch-utils`, `Makefile.ccc`, `Makefile.luaz`, and `Makefile.perlz` (`test-perlz-musl` PASS).
  - Dual-stage `perlz` lexer & parser rescue (`perlz_lexer.{h,c}` Stage A/B with nested paired delimiters `m{}`, `s{}{}`, `q[]`, `qq{}`, `--dump-tokens`, `--parse-only`; rescued `perlz_parser.c` with secondary `"..."` `$u->{name}`/`${tag}`/`$u->{k}->[i]` interpolation, fat-comma auto-quoting, unified `$a->{k}[0]->($h{bare})` postfix chains, `keys %$ref`, `@$ref`, trailing `if`/`unless` modifiers) + `ccc_c` function-pointer typedef declarator extraction fix (`compiler_frontend.c`).
- **Plain-Text Proof Logs (Zero JSON):**
  - `omnivault/proof_aderegt_dual_split.txt` (22/22 PASS: `[SPLIT-01..22]`, `-O3`, ASan+UBSan `detect_leaks=1`, C++20 ABI guard, ELF/purity, self-hosted `wrap -> prompt`, static `musl-gcc`, Repo #10 standalone build/test/`musl-all`, TLS-1.3 SHA-256 lock, 18/18 `lib/perlz/**/*.pm`)
  - `omnivault/proof_aderegt_perlz_rescue.txt` (20/20 PASS: `[ADE-01..05]`, `[PLEX-01..06]`, `[PPAR-01..06]`, `[CCCP-01..03]`)
  - `omnivault/proof_full_ccc_c_backend.txt` (20/20 PASS)
  - `omnivault/proof_full_luaz_perlz.txt` (16/16 PASS)
  - `omnivault/proof_full_stack_summary.txt` (199/199 Combined PASS, `OVERALL: PASS`)
  - `omnivault/proof_glue_upgrade_summary.txt` (121/121 Baseline PASS)
</current_state>

---

<active_sprint>
## 2. Active Sprint

**IDLE — Awaiting next sprint specification (or user sign-off to commit and run `./sync_and_build_all.sh` across all 10 repos).**
(Co-Equal Layer 0 Dual-Engine Split & Repo #10 `a-de-regt` completed with 22/22 `[SPLIT-01..22]` PASS and 199/199 combined gates green in `omnivault/proof_full_stack_summary.txt`.)
</active_sprint>

---

<safety_and_gates>
## 3. Hard Linkage & Proof Invariants

| Artifact | `libdl` Allowed? | `-pthread` Allowed? | `libstdc++` Allowed? |
| :--- | :--- | :--- | :--- |
| `libarchutils.a` / `libarchutils.so` | **NO** | **NO** (0 `DT_NEEDED` enforced by `audit-footprint`) | **NO** |
| `ccc`, `ccc_glue` | **NO** | **NO** | **NO** |
| `libluaz.a` / `libluaz.so` / `luaz` (Stage 1/1.5) | **NO** | **NO** (2-thread TSan harness only) | **NO** |
| `libperlz.a` / `libperlz.so` | **NO** | Runtime worker threads only | **NO** |
| `miniperl` (Stage 1) / `perlz` (Stage 1/1.5) | **NO** | Worker/TSan harness only | **NO** |
| `arch-utils` (embedded `perlz`) | **NO** | Strictly scoped to `%.aupz.o` & final binary; NEVER in `libarchutils.{a,so}` | **NO** |
| `omnivault` (58 vs 58, applet #61) | **NO** | Strictly scoped to final binary | YES (10 C++20 `omnivault_*.cc` modules) |
| `perlz-dynamic` & `luaz-dynamic` (Stage 2 ONLY) | **YES** (`RTLD_NOW \| RTLD_LOCAL` + `-Wl,--export-dynamic`) | 2-thread TSan test harness only | **NO** |

- **Stage-2 Firewalls:** `utility_cdef_direct_call.o` is isolated strictly to `_install/bin/luaz-dynamic`; `perlz_dynaloader_posix.o` (`-DPERLZ_ENABLE_DYNALOADER=1`) is isolated strictly to `_install/bin/perlz-dynamic`.
- **Shell Safety Note:** Always single-quote `'./export_>_<repo>.sh'` (because `>` is a shell redirection operator) or run `./sync_and_build_all.sh` when ready to propagate downstream.
- **Temporary Verification Workspace:** `omnivault/_build_verify/` (ephemeral `.o`/`.so` fixtures, C++20 dogfood executables, and C89 sysinc shims; never run `git push` automatically).
</safety_and_gates>

---

<possible_next_steps>
## 4. Prioritized Next Steps

1. **Downstream Export & 9-Repo Sync (`make export-all` & `./sync_and_build_all.sh`):**
   - Review `git status` in `~/omnivault`, update any new filenames in `'./export_>_*.sh'` (`luaz.hpp`, `examples/embed_luaz_cc.cc`, new `test_*.c`), commit the 157/157 `omnivault` checkpoint, then run `./sync_and_build_all.sh` across all 9 repos (`omnivault`, `arch-utils`, `perlz`, `luaz`, `ccc`, `echelon`, `runepkg`, `pacfiend`, `util_dvf`).
2. **`omniash` (`sh`) — Pure ANSI C89 POSIX Shell:**
   - Build clean-room POSIX `sh` atop Layer 0 (`utility_cmd_dispatch`, `utility_lexer`, `utility_scanner`, `utility_arena`) behind `#ifdef ARCH_UTILS_EMBED_OMNIASH`.
3. **Additional `ccc_codegen` Targets (`aarch64` / `riscv64`):**
   - Extend `utility_ccc_ir` + `utility_ccc_elf64_writer` with `aarch64` and `riscv64` ELF64 emitters.
</possible_next_steps>
