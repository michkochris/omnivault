# Walkthrough: `arch-utils` UX, Batch Fetching, Tri-Distro `vercmp` & `proof.txt`

## 1. Overview

This walkthrough documents the completed Layer 0 package manager UX, multi-package batch pipeline, unified tri-distro `vercmp`, and isolated 9/9 `proof.txt` verification suite for `arch-utils` (`deb-pkg`, `rpm-pkg`, `arch-pkg`), compiled under strict ANSI C89 (`-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`) with **0 warnings** and **zero host root mutation**.

---

## 2. Key Changes Made

### A. Unified Tri-Distro Version Comparison (`utility_tri_vercmp`)
- **`utility_tri_pkg_deb.c`**:
  - Fixed `deb_char_order()` so `'\0'` maps to `0` (matching Debian Policy §5.6.12: `~ (-1) < empty/digits (0) < letters < punctuation (+256)`).
  - Implemented `deb_split_version()` to parse optional numeric `epoch:` prefixes and split `upstream` vs. `-debian_revision` at the last `'-'`, ensuring epoch precedence (`1:1.0-1 > 2.0-1`) and pre-release tilde sorting (`1.0~rc1-1 < 1.0-1`) work accurately.
- **`utility_tri_pkg.h` / `utility_tri_pkg.c`**:
  - Added unified `utility_tri_vercmp(utility_distro_id_t distro, const char *v1, const char *v2)` dispatching to `utility_tri_pkg_deb_vercmp()`, `utility_tri_pkg_rpm_vercmp()` (EVR + `~` + `^`), and `utility_tri_pkg_alpm_vercmp()` (libalpm `epoch:pkgver-pkgrel`).

### B. Pure Blue / Cyan / White UX & `NO_COLOR` Hygiene
- **`utility_tri_pkg.h` / `utility_tri_pkg.c`**:
  - Added `utility_ui_use_color(FILE *out)`, returning `1` only when `isatty(fileno(out))` is true and `NO_COLOR` is unset/empty. Wired into all existing `utility_ui_*` helpers so redirected logs and `proof.txt` contain **zero ANSI escape bytes**.
  - Added aligned `->` batch formatters:
    - `utility_ui_print_batch_header()` (Bold White `[arch-utils] <distro> <op>`, Blue root path)
    - `utility_ui_print_batch_stage()` (Cyan `->`, Bright White stage message)
    - `utility_ui_print_batch_row()` (Blue pkg/new version, Cyan `->`, Bold White `[INSTALL|UPGRADE|DOWNGRADE|SAME]`)
    - `utility_ui_print_batch_complete()` (`[OK]` / `[FAIL]` summary)

### C. Batch `--install` & `--upgrade [--dry-run]` (`arch_utils_main.c`)
- Expanded CLI batch capacity to 64 packages (`CLI_MAX_BATCH_PKGS`).
- **`--install | -i <pkg1> [pkg2 ...]`**:
  1. Resolves all requested items (supporting both repo names via `pkginfo.bin` and local `.deb`/`.rpm`/`.pkg.tar.*` files).
  2. Compares against `installed_pkg.bin` via `utility_tri_vercmp()` to classify `[INSTALL]`, `[UPGRADE]`, `[DOWNGRADE]`, or `[SAME]`.
  3. Prints the aligned `->` transaction summary.
  4. **Skips `[SAME]` items** during `utility_repo_download_multiple()` and extraction so re-running a batch command is fast and idempotent.
  5. Verifies SHA-256/signatures, extracts to the target root, and updates `installed_pkg.bin`.
- **`--upgrade [--dry-run]`**:
  - Scans `installed_pkg.bin` against `pkginfo.bin` via `utility_tri_vercmp()`, prints all outdated packages as `old -> new [UPGRADE]`, and applies the batch pipeline unless `--dry-run` is passed.

### D. Verification Suite & Exporter Wiring
- **`test_pkg_vercmp_ux.c`**: Strict C89 unit tests covering `deb-pkg`, `rpm-pkg`, and `arch-pkg` version ordering plus Blue/Cyan/White palette and `NO_COLOR` / non-TTY zero-ANSI stripping.
- **`test_pkg_batch_proof.sh`**: Isolated 9-check runner generating synthetic `.deb`, `.rpm`, and `.pkg.tar.gz` packages into `/tmp/arch_utils_batch_proof_$$` with `*_host=no`, verifying multi-package batch installs for all 3 backends, confirming host `/srv/lib` and `/var/lib/*` remain untouched, and writing `proof.txt`.
- Wired `test-pkg-batch-proof` into `Makefile`, `Makefile.arch-utils`, and `export_>_arch-utils.sh`, then propagated via `make export-all`.

---

## 3. Verification Results

### `proof.txt` (9/9 Checks Passed)
```text
[BUILD]   arch-utils (C89 strict, TLS_HYBRID=1)      : PASS (0 warnings)
[VERCMP]  deb-pkg  epoch/tilde/revision ordering     : PASS
[VERCMP]  rpm-pkg  EVR/tilde/caret ordering          : PASS
[VERCMP]  arch-pkg pacman vercmp ordering            : PASS
[UX]      Blue/Cyan/White TTY + NO_COLOR strip check : PASS
[BATCH]   deb-pkg  batch fetch/install (alt root)    : PASS (2 pkgs)
[BATCH]   rpm-pkg  batch fetch/install (alt root)    : PASS (2 pkgs)
[BATCH]   arch-pkg batch fetch/install (alt root)    : PASS (2 pkgs)
[ISOLATE] Host root & native DBs untouched           : PASS
================================================================================
VERDICT: ALL PACKAGE MANAGER CHECKS PASSED (9/9)
================================================================================
```

### Regression & Export Checks
- **Layer 0 regression suite (`test-layer0`)**: `ALL 29 LAYER 0 ARCH-UTILS TESTS PASSED`.
- **Downstream `arch-utils` export**: Built cleanly with **0 warnings** under both `TLS_HYBRID=0` and `TLS_HYBRID=1`.
