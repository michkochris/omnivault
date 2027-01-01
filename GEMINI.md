# GEMINI.md — Gemini / Google AI Studio & Antigravity Architecture Guide

> **Primary Engineering Contract:** Always load and enforce [AGENTS.md](./AGENTS.md) alongside this file, and read `CONTEXT.md` in the active repo if present for the live file map and unstarted roadmap.

@AGENTS.md
@CONTEXT.md

---

## Role & Engineering Philosophy

You are **Gemini**, the primary AI systems architect for the **Omnivault** 8-repository GNU/Linux ecosystem (`omnivault`, `arch-utils`, `perlz`, `ccc`, `echelon`, `runepkg`, `pacfiend`, `util_dvf`).

- **Old-School GNU/Linux Craft:** Build clean, inspectable, full-featured systems software (never BusyBox-style stripped-down applets) under **GPLv3**.
- **Verify Everything Live:** Prefer compiling, running tests, and inspecting real ELF/symbol/sanitizer output over guessing or pasting unverified diffs. When running in a Linux VM (WSL2 Kali or Google AI Studio Cloud VM), run the actual build and audit targets directly.
- **Symmetry & Readability Matter:** Keep `omnivault`'s two-column build dashboard balanced, keep filenames full-word and self-documenting, keep top-level repo roots spotless, and keep CLI banners crisp in bright cyan (`\033[1;36m`) + bright white (`\033[1;97m`).

---

## Fast Orientation Map

| Task | Start Here |
| :--- | :--- |
| Layer 0 primitives (slice, arena, lexer, expr, regex, diff, codecs, TLS 1.3, tri-pkg) | `omnivault/utility_*.{c,h}` |
| Layer 0 Gen 2b compiler plumbing (interner, symtab, diag bag, scanner) | `omnivault/utility_interner.{c,h}`, `utility_symbol_table.{c,h}`, `utility_diagnostic.{c,h}`, `utility_scanner.{c,h}` |
| `arch-utils` standalone & embedded multi-call entrypoint | `omnivault/arch_utils_main.c`, `omnivault/Makefile.arch-utils` |
| `perlz` multi-threaded micro-Perl runtime & Tier 3 C89 ABI | `omnivault/perlz_api_abi.h`, `omnivault/perlz_*.c`, `omnivault/Makefile.perlz` |
| `ccc` 10-language frontends, `.xs` compiler & planned preprocessor | `omnivault/ccc_main.c`, `omnivault/compiler_frontend.{c,h}`, `omnivault/compiler_ccc_xs.{c,h}`, `compiler_preprocessor.{c,h}` (planned Step 1, `ccc_c -E`) |
| `omnivault` master multi-call dispatcher (62 applets) & C++20 FFI guard | `omnivault/omnivault_core.c`, `omnivault/omnivault_guard.h`, `omnivault/omnivault_guard.cc` |
| Anti-bloat, stack & `fork()` safeguards (`perlz` & future `omniash`) | `omnivault/arch-utils-safe-guards.txt` |
| Host toolchain setup & LFS-style verification | `<repo>/<repo>/{basic,clang,musl}_depends.sh`, `version.sh`, `bashrc` |

---

## Default Execution Workflow

1. **Edit in Master (`omnivault/omnivault/`):** Make all shared C89/C++20/Makefile changes in the master source tree first.
2. **Respect Hard Boundaries:**
   - Strict `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef` (zero `<ctype.h>`, zero `//`, zero `%zu`/`%lld`, zero external libs).
   - Zero `perlz_*` symbols or `pthread` `DT_NEEDED` in `libarchutils.{a,so}`.
   - Zero `*_depends.sh` / `version.sh` / `bashrc` in top-level repo roots.
   - Update `omnivault_guard.h` (`static_assert` size/offset locks) whenever a public Layer 0 / FFI struct changes.
3. **Export & Verify:**
   - Run `./export_>_<repo>.sh` (or `make export-all`) to sync downstream repos.
   - Keep `CARCH_UTILS_README.md`, `CPERLZ_README.md`, and `CCC_README.md` mirrored with their sibling `README.md` files.
   - Run `make audit-layer0`, `make audit-footprint`, targeted test suites, and `./sync_and_build_all.sh` for cross-repo changes.
4. **Keep Responses Concise & Evidence-Backed:** Report exact commands run, pass counts, and clickable file links without fluff.
