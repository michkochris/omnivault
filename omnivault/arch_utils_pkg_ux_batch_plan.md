# Assessment & Implementation Plan: `arch-utils` UX, Batch Fetching, Tri-Distro `vercmp` & `proof.txt`

## 1. Codebase Assessment (What Exists vs. Gaps Found)

Inspecting `utility_tri_pkg.c`, `utility_tri_pkg_deb.c`, `utility_tri_pkg_rpm.c`, `utility_tri_pkg_alpm.c`, `utility_tri_pkg_dep.c`, and `arch_utils_main.c` revealed **4 concrete gaps**:

1. **Debian `vercmp` Bug & Missing Unified Dispatcher:**
   - `utility_tri_pkg_rpm_vercmp()` (EVR + `~` + `^`) and `utility_tri_pkg_alpm_vercmp()` (libalpm `epoch:pkgver-pkgrel`) are already complete and accurate.
   - **Gap:** `utility_tri_pkg_deb_vercmp()` in `utility_tri_pkg_deb.c` currently does **not** split `epoch:upstream-revision`, and `deb_char_order('\0')` returns `256` instead of `0` (breaking `~` vs end-of-string and epoch ordering such as `1:1.0-1 > 2.0-1`).
   - **Gap:** No unified `utility_tri_vercmp(utility_distro_id_t distro, const char *v1, const char *v2)` dispatcher exists yet.

2. **UI Theme & `NO_COLOR` Hygiene (`utility_tri_pkg.c`):**
   - `utility_ui_theme_arch_utils()` already defines the Blue (`\033[1;34m`), Cyan (`\033[1;36m`), Bright White (`\033[1;37m`), and `->` arrow palette.
   - **Gap:** Output helpers only check `isatty(fileno(out))` and do **not** honor the `NO_COLOR` environment variable.
   - **Gap:** No structured `->` batch transaction helpers exist (`batch header`, `stage`, `pkg old -> new [ACTION]`, `batch complete`).

3. **Single-Package-Only `--install` CLI (`arch_utils_main.c`):**
   - `arch_utils_main.c` currently caps positional args at `pos_args[8]` and `--install` only handles `pos_args[0]`.
   - **Gap:** Multi-package batch resolution, `old -> new [INSTALL|UPGRADE|SAME]` classification via `utility_tri_vercmp()`, batch `utility_repo_download_multiple()` fetching, and `--upgrade` dry-run/apply are not yet wired.

4. **Verification Suite & `proof.txt` Contract:**
   - No dedicated `test_pkg_vercmp_ux.c` or `test_pkg_batch_proof.sh` exists yet to verify all 9 checks in an isolated alternate root and emit `proof.txt`.

---

## 2. Implementation Plan

### Stage 1: Fix Debian `vercmp` & Add Unified `utility_tri_vercmp()`
- **Files:** `utility_tri_pkg.h`, `utility_tri_pkg.c`, `utility_tri_pkg_deb.c`
- Fix `utility_tri_pkg_deb_vercmp()` in `utility_tri_pkg_deb.c`:
  - Parse optional `epoch:` prefix (numeric; default `0`).
  - Split `upstream_version` and optional `-debian_revision` at the **last** `'-'`.
  - Fix `deb_char_order(int c)`: `'\0' -> 0`, `'~' -> -1`, `isdigit -> 0`, `isalpha -> c`, other -> `c + 256` (exact Debian Policy §5.6.12 ordering: `~ < empty < letters < punctuation`).
  - Compare epoch, then upstream segment, then revision segment.
- Expose `int utility_tri_vercmp(utility_distro_id_t distro, const char *v1, const char *v2)` in `utility_tri_pkg.h` / `utility_tri_pkg.c` dispatching to `utility_tri_pkg_deb_vercmp`, `utility_tri_pkg_rpm_vercmp`, and `utility_tri_pkg_alpm_vercmp`.

### Stage 2: Pure Blue / Cyan / White UX & `NO_COLOR` Hygiene
- **Files:** `utility_tri_pkg.h`, `utility_tri_pkg.c`
- Add `int utility_ui_use_color(FILE *out)`: returns `1` only when `out != NULL`, `isatty(fileno(out))`, and `getenv("NO_COLOR")` is unset or empty. Wire into all existing `utility_ui_*` functions.
- Add clean `->` batch formatters:
  - `utility_ui_print_batch_header(theme, out, distro_label, op_label, root_path)`
  - `utility_ui_print_batch_stage(theme, out, stage_msg)`
  - `utility_ui_print_batch_row(theme, out, pkg_name, cur_ver, new_ver, action_tag)`
  - `utility_ui_print_batch_complete(theme, out, count, err_count)`
- Palette mapping:
  - Bold/Bright White: `[arch-utils]` header, `[OK]` banner, action tags
  - Cyan: `->` arrows, stage lines
  - Blue: package names, versions, root paths
  - Auto-stripped to 100% plain text when `!isatty` or `NO_COLOR` is set.

### Stage 3: Batch Fetching, Transaction Summary & `--upgrade` in `arch_utils_main.c`
- **File:** `arch_utils_main.c`
- Expand positional argument array from `8` to `64` (`#define CLI_MAX_BATCH_PKGS 64`).
- Upgrade `--install | install | -i <pkg1> [pkg2 ...]` to run the full batch pipeline across `deb-pkg`, `rpm-pkg`, and `arch-pkg`:
  1. Print batch header (`root: <target_root>`).
  2. Resolve all requested items (supporting both repo package names via `pkginfo.bin` and local package files `.deb`/`.rpm`/`.pkg.tar.*`).
  3. Look up each package in `installed_pkg.bin` and classify via `utility_tri_vercmp(distro, cur_ver, target_ver)` into `[INSTALL]`, `[UPGRADE]`, `[DOWNGRADE]`, or `[SAME]`.
  4. Print aligned `->` transaction summary rows.
  5. Batch-download all remote packages in one `utility_repo_download_multiple()` call (displaying `-> Fetching N packages ...`).
  6. Verify SHA-256 / signatures, extract into target root via `ops->install_primitive()`, and print `[OK] Batch complete: N packages installed (0 errors)`.
- Add `--upgrade | upgrade [--dry-run]` subcommand: scans `installed_pkg.bin` against `pkginfo.bin` using `utility_tri_vercmp()`, prints aligned `old -> new [UPGRADE]` rows, and (unless `--dry-run`) runs the same batch fetch/install pipeline.

### Stage 4: Verification Suite & `proof.txt` Contract (9/9 Checks)
- **`omnivault/test_pkg_vercmp_ux.c`** (strict C89, 0 warnings):
  - `[VERCMP]` `deb-pkg` epoch/tilde/revision ordering (e.g., `1:1.0-1 > 2.0-1`, `1.0~rc1-1 < 1.0-1`, `1.0-1 < 1.0-2`, `1:1.3.dfsg-3 < 1:1.3.dfsg-3.1`).
  - `[VERCMP]` `rpm-pkg` EVR/tilde/caret ordering (e.g., `1.0~beta1-1 < 1.0-1 < 1.0^20260101-1`, `1:1.0-1 > 2.0-1`).
  - `[VERCMP]` `arch-pkg` pacman `vercmp` ordering (e.g., `1:1.0-1 > 2.0-1`, `1.0a-1 < 1.0-1`, `1.0-1 < 1.0-2`).
  - `[UX]` Blue/Cyan/White formatting check + `NO_COLOR=1` and non-TTY zero-ANSI verification.
- **`omnivault/test_pkg_batch_proof.sh`**:
  - Runs strictly against `/tmp/arch_utils_batch_proof_$$` with `deb_host=no`, `rpm_host=no`, `arch_host=no`, `allow_live_root=0`.
  - Builds `arch-utils` (`TLS_HYBRID=1`, strict C89, 0 warnings) + `test_pkg_vercmp_ux`.
  - Runs multi-package batch install tests for `deb-pkg`, `rpm-pkg`, and `arch-pkg` into isolated alternate roots (verifying `->` output, `installed_pkg.bin` records, and zero host `/srv/lib` or `/var/lib/*` mutation).
  - Emits pure plain text (zero JSON, zero ANSI) to stdout and `proof.txt` with `VERDICT: ALL PACKAGE MANAGER CHECKS PASSED (9/9)`.
- Wire `test-pkg-batch-proof` into `Makefile`, `Makefile.arch-utils`, and `export_>_arch-utils.sh`, then verify zero regressions on existing Layer 0 (29/29), Hybrid/RPM v6 (13/13), and Security Audit (11/11) suites.
