# AGENTS.md — Omnivault 8-Repository Systems Engineering Contract

> **Owner:** Christopher Michko (`michkochris@gmail.com`)  
> **Motto:** Clean-room GPLv3, high-performance, high-grade ANSI C89 core + C++20 FFI with Dual-Toolchain GCC/Clang compiler optimizations (`-O3`, LTO, IPA-PTA, ThinLTO, `lld`, PGO, BOLT, static `musl`)  
> **License:** GNU GPLv3 (Platinum Shield — 100% clean-room, zero proprietary blobs)  
> **Target Platform:** Debian / Kali Linux (native & WSL2) + static `musl` bare-metal / initramfs

---

## 1. Multi-Repository Topology & Master Source of Truth

All 8 sibling repositories live flat under `~/` and follow a strict **directional export** architecture:

| Repo | Layer / Role | Master Source |
| :--- | :--- | :--- |
| **`omnivault`** | Layer 1 master multi-call binary (62 applets, C89 + C++20 FFI) & export hub | `~/omnivault/omnivault/` |
| **`arch-utils`** | Layer 0 pure ANSI C89 rescue binary & `libarchutils.{a,so}` foundation | Exported via `export_>_arch-utils.sh` |
| **`perlz`** | Multi-threaded micro-Perl runtime, `libperlz.{a,so}` Tier 3 ABI (`perlz_api_abi.h`), `perlz.hpp` | Exported via `export_>_perlz.sh` |
| **`ccc`** | Clean C89 Compiler Collection (`ccc_c`, `ccc_cc`, `ccc_java`, `ccc_fortran`, `ccc_go`, `ccc_rust`, `ccc_zig`, `ccc_ada`, `ccc_cobol`, `ccc_xs`) | Exported via `export_>_ccc.sh` |
| **`echelon`** | Layer 4 dedicated `/init` PID 1 (`omnivault_solaris.c` + `omnivault_titan.cc`) | Exported via `export_>_echelon.sh` |
| **`runepkg`** | Layer 2 Debian `.deb` package manager | Exported via `export_>_runepkg.sh` |
| **`pacfiend`** | Layer 2 Arch Linux ALPM manager + `crackpkg` | Exported via `export_>_pacfiend.sh` |
| **`util_dvf`** | Layer 2 Fedora/RPM package tooling | Exported via `export_>_util_dvf.sh` |

### Directional Sync & README Mirrors
- **Always edit shared Layer 0 / engine code in `~/omnivault/omnivault/` first**, then propagate downstream with `./export_>_<repo>.sh` or `make export-all` and verify with `./sync_and_build_all.sh`.
- Keep master README mirrors in sync with their sibling repo READMEs:
  - `~/omnivault/omnivault/CARCH_UTILS_README.md` <-> `~/arch-utils/README.md`
  - `~/omnivault/omnivault/CPERLZ_README.md` <-> `~/perlz/README.md`
  - `~/omnivault/omnivault/CCC_README.md` <-> `~/ccc/README.md`

---

## 2. Directory Layout & Naming Discipline

- **Top-level repo root (`~/<repo>/`) is strictly reserved** for `README.md`, `LICENSE`, `AGENTS.md`, `GEMINI.md`, `docs/`, `.gitignore` (plus Google AI Studio app files in `omnivault`).
  - **NEVER** place `*_depends.sh`, `version.sh`, `bashrc`, or build scripts in top-level repo roots. They belong inside `~/<repo>/<repo>/`.
- **Flat source tree** inside `~/<repo>/<repo>/` — zero nested source subdirectories; all build artifacts stage exclusively into `_install/` with **zero symlinks**.
- **Full-word filenames only** (no cryptic short abbreviations):
  - `omnivault_*.{c,h,cc}` (never `omni_*`)
  - `utility_*.{c,h}` (e.g., `utility_expression.c`, `utility_network.c`, `utility_http_2.c`, `utility_http_3.c`, `utility_diagnostic.c`, `utility_symbol_table.c`, `utility_scanner.c`, `utility_interner.c`, `utility_execute.c`, `utility_command.c`)
  - `perlz_*.{c,h}` (e.g., `perlz_api_abi.h`, `perlz_command.c`, `perlz_channel.c`, `perlz_file_io.c`, `perlz_parser.c`, `perlz_system.c`, `perlz_value.c`, `perlz_virtual_machine.c`)
  - `compiler_frontend.{c,h}`, `compiler_ccc_xs.{c,h}`, `compiler_preprocessor.{c,h}` (planned C89/C++ preprocessor for `ccc_c -E` / `ccc_cc -E`)
- **Persistent runtime storage:** strictly under `/srv/lib/arch-utils_dir` (never `/var/lib`). Live host root `/` mutations require **both** `--allow-live-root` (or `allow_live_root=1`) **and** `ARCH_UTILS_ALLOW_LIVE_ROOT=1`.

---

## 3. Iron Rules — Strict ANSI C89 & Layer 0 Purity

Every C file in Layer 0 (`utility_*.c`), `perlz`, `ccc`, and C89 cores must compile cleanly under:
```sh
-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef
```
- **Zero external shared libraries:** Never `#include` or link `zlib.h`, `lzma.h`, `zstd.h`, `openssl/*`, `curl/*`. Use Layer 0 clean-room implementations (`utility_deflate`, `utility_xz`, `utility_zstd`, `utility_tls13`, `utility_keccak`, `utility_mlkem768`, `utility_network`, `utility_http_fsm`).
- **Strict C89 portability:**
  - Zero `//` comments (use `/* ... */`).
  - Zero `<ctype.h>` (avoid locale leakage; write tiny ASCII helpers).
  - Zero `<stdint.h>` / `<stdbool.h>` assumptions (use `utility_portable.h` types).
  - Zero `%zu` / `%lld` in `printf` (cast to `(unsigned long)` / `(long)` with `%lu` / `%ld`).
  - Declare all local variables at the top of blocks before statements.
- **Layer 0 Library Isolation (`libarchutils.{a,so}`):**
  - **0 `perlz_*` symbols** in `libarchutils.a` and `libarchutils.so`.
  - **0 `pthread` `DT_NEEDED` entries** on `libarchutils.so` (scope `-pthread` strictly to `%.aupz.o` and final binaries that embed `perlz`).
  - Guard embedded runtimes in `arch_utils_main.c` behind `#ifdef ARCH_UTILS_EMBED_PERLZ` (and `#ifdef ARCH_UTILS_EMBED_OMNIASH` for future `sh`).
- **Zero `getenv()` inside `libperlz`:** Environment variables (`PERLZ_PATH`) are read strictly in `perlz_command.c` (with `--no-env` override). Never read `PERL5LIB` / `PERL5OPT`, never implicitly search `.`.

---

## 4. Anti-Bloat & Runtime Safeguards (`arch-utils-safe-guards.txt`)

`arch-utils` and `omnivault` are full-featured GNU/Linux systems tools (never BusyBox feature-stripping), but **accidental bloat and runtime blowups are hard-blocked**:
1. **No stray `static` scratch buffers** in `.c` files (use `utility_arena_t`, explicit VM/shell structs, or tiny stack buffers).
2. **No `static const` lookup tables in `.h` headers** (declare `extern const` in `.h`, define once in `.c`).
3. **Reuse Layer 0 engines** (`utility_lexer`, `utility_scanner`, `utility_expression`, `utility_regex`, `utility_interner`, `utility_symbol_table`, `utility_diagnostic`, `utility_arena`) — never duplicate algorithms inside `perlz`, `ccc`, or `omniash`.
4. **Link-time GC:** Compile binary objects with `-ffunction-sections -fdata-sections` and link with `-Wl,--gc-sections`.
5. **Stack & `fork()` hygiene (especially for static `musl` & `omniash`):**
   - Keep recursive parser/eval frames tiny and enforce hard recursion-depth caps.
   - If multi-threaded `perlz` spawns a command, always `fork()` + `exec` cleanly.
   - Signal handlers (`SIGINT`, `SIGCHLD`) may ONLY set `volatile sig_atomic_t` flags.

---

## 5. Verification Gates (Run Before Declaring Done)

- **Layer 0 & Footprint:** `make audit-layer0`, `make audit-footprint`, `make check-purity`
- **C++20 ABI Lock:** `omnivault_guard.h` / `test_omni_ffi_guard.cc` (`g++ -std=c++20`; compile `omnivault_guard.cc` and `omnivault_security.cc` without `-fno-exceptions` for the guard test)
- **Triple-Green Sanitizer Matrix (where applicable):** `-O3`, ASan+UBSan, TSan, plus `make musl-all` (`STATIC=1` static `musl` proof)
- **Full Multi-Repo Gate:** `cd ~/omnivault/omnivault && ./sync_and_build_all.sh` (all 8/8 repos green)

---

## 6. CLI Branding & Documentation Style

- **Color Palette:** Bright cyan (`\033[1;36m`) for borders/emblems/brackets/flags + bright white (`\033[1;97m`) for text/accents across `arch-utils`, `perlz`, and `ccc`. **Never use yellow/gold.** Always check `isatty(fileno(out))` and `NO_COLOR`, falling back cleanly to 7-bit ASCII.
- **README Conventions:**
  - Tiny icon SVG inline before the title and major headings; usage SVG in the center `Usage` section; wide logo SVG at the very bottom.
  - Reserve the **`⚡` lightning bolt emoji** exclusively for the **`## ⚡ Binary Autocomplete`** section.
  - Debian/Kali helper scripts inside `<repo>/<repo>/`: `./basic_depends.sh`, `./clang_depends.sh`, `./musl_depends.sh`, `./version.sh`, and `source ./bashrc`.
