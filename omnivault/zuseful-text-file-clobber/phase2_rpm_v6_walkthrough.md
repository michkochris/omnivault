# Walkthrough: Phase 1 & Phase 2 — Hybrid PQC TLS 1.3, RPM v6 Hardening, and Host `--sync` Isolation

## Overview

This walkthrough summarizes the completed **Phase 1 (Hybrid PQC TLS 1.3)** and **Phase 2 (RPM v6 Hardening + `--update` / `--sync` CLI separation + `*_host` config boundaries)** implementation across Omnivault's Layer 0 pure ANSI C89 stack (`arch-utils`), along with all verification results.

---

## 1. Phase 2: RPM v6 Hardening (`utility_tri_pkg.h`, `utility_tri_pkg_rpm.c`)

### Dual-Signature Coexistence (Tag 278 + Tag 268)
- Extended `utility_rpm_sig_info_t` in `utility_tri_pkg.h` with explicit fields for OpenPGP v6 (`has_openpgp_v6_sig`, `openpgp_sig_count`, `openpgp_sig_bytes`), legacy RSA (`has_legacy_rsa_sig`, `legacy_rsa_sig_bytes`), and header payload digests (`payload_sha256`, `payload_sha256_alt`).
- In `rpm_parse_metadata_fd()`, Tag 278 (`RPMSIGTAG_OPENPGP`, `RPM_TYPE_STRING_ARRAY`/`RPM_TYPE_STRING`) and Tag 268 (`RPMSIGTAG_RSA`, `RPM_TYPE_BIN`) are parsed independently so dual-signed RPM v6 packages track both simultaneously while preserving `has_pgp_sig = 1` for backward compatibility.

### 64 KB OpenPGP v6 Hybrid Buffer Capacity
- Defined `RPM_OPENPGP_BUF_CAP = 65536U` (64 KB) in `utility_tri_pkg_rpm.c`.
- Added `rpm_inspect_openpgp_v6_tag()` to validate and inspect each NUL-terminated packet in Tag 278 against store bounds and `RPM_OPENPGP_BUF_CAP`, safely supporting ~42–45 KB hybrid ML-DSA-87 + Ed448 public certificates and signature packets without truncation or buffer overflow.

### Header-Only Payload Digest Verification (`5092` / `5097`)
- Extracted `RPMTAG_PAYLOADSHA256` (`5092U`) and `RPMTAG_PAYLOADSHA256ALT` (`5097U`) from the immutable main header in `rpm_parse_metadata_fd()`.
- Normalized and compared hex digests case-insensitively (`rpm_normalize_sha256_hex()` + `rpm_hex_eq_ci()`) so uppercase header digests never trigger false mismatches.
- Added streaming `rpm_verify_payload_sha256()`:
  - Verifies `5092` over the compressed payload stream (`payload_offset..EOF`).
  - Verifies `5097` over the uncompressed CPIO stream (via `utility_fluxmatter_open_decompress()` when compressed).
  - Wired into Gate 3A of `rpm_install_primitive()` and exposed via `utility_tri_pkg_rpm_inspect_ex()`.

### Strict Ascending Header Tag Enforcement
- Enforced `tag > prev_tag` across both the signature header index and immutable main header index in `rpm_parse_metadata_fd()`, rejecting out-of-order or duplicate tag entries with `UTILITY_ERR_PROTOCOL`.

---

## 2. Config Boundaries & `--update` vs. `--sync` Separation

### Host-Sync Config Keys (`utility_config.h`, `utility_config.c`)
- Added `deb_host` (alias for `dpkg_host`) and `arch_host` (alias for `pacman_host`) alongside `rpm_host`, accepting both `yes`/`no` and `auto`/`none`.
- Added `utility_tri_cfg_host_sync_enabled(cfg, distro)` to evaluate per-distro host sync policy cleanly.
- Native host package databases (`/var/lib/dpkg`, `/var/lib/rpm`, `/var/lib/pacman`) are **never** mutated; when `*_host=no` or an alternate `--root=<dir>` is active, writes stay strictly isolated in the target root's re-anchored binary DB.

### Separate `--update` and `--sync` Commands
- **`utility_tri_pkg.c`**: Added $O(N \log N)$ atomic batch commit `utility_tri_pkg_record_installed_batch()` (deduplicated two-pointer sorted merge writing `installed_pkg.bin` and `installed_autocomplete.bin` in a single atomic rename) and `utility_tri_pkg_sync_host()`.
- **Distro Backends**:
  - `deb-pkg` (`utility_tri_pkg_deb.c`): `deb_sync_host()` parses `/var/lib/dpkg/status` read-only (`Package:`, `Status: ... installed`, `Version:`, `Architecture:`).
  - `rpm-pkg` (`utility_tri_pkg_rpm.c`): `rpm_sync_host()` queries host RPM metadata read-only (`rpm -qa --qf ...` with clean 0-pkg no-op on non-RPM hosts).
  - `arch-pkg` (`utility_tri_pkg_alpm.c`): `alpm_sync_host()` parses `/var/lib/pacman/local/*/desc` read-only (`%NAME%`, `%VERSION%`, `%ARCH%`, with clean 0-pkg no-op on non-Arch hosts).
- **CLI (`arch_utils_main.c`)**:
  - `--update` / `update [file]` syncs remote repository metadata (`ops->sync_index` / `ops->index_from_file`).
  - `--sync` / `sync` imports host installed packages into the target root's hybrid binary DB (`ops->sync_host`), honoring `*_host=no` when targeting live root `/`.
  - `--status` displays `Host Sync: yes|no`.

---

## 3. TLS Group Tracing & Unified Verification Harness

- **`utility_tls13_hybrid.c`**: Added `ARCH_UTILS_TLS_TRACE=1` stderr trace emitting `[TLS-TRACE] host=<sni> group=0x11EC (X25519MLKEM768) hrr=<0|1>` (or `0x001D (X25519)`).
- **`test_rpm_v6.c`**: Standalone strict-C89 harness generating synthetic RPM v6 fixtures for all 4 Phase 2 checks.
- **`test_hybrid_rpm_suite.sh`**: Unified 13-check plain-text verification runner (zero JSON, zero ANSI escape codes).
- **`Makefile` & `Makefile.arch-utils`**: Added `make test-rpm-v6` and `make test-hybrid-suite` targets.

---

## 4. Verification Results

### Unified 13-Check Suite (`bash ./test_hybrid_rpm_suite.sh`)
```text
[BUILD]   TLS_HYBRID=1 | arch-utils | C89 strict | 0 warnings
[KAT]     FIPS 202/203 (43/43)                      : PASS
[TLS]     0x11EC X25519MLKEM768 (Cloudflare/Fedora) : PASS (hrr=0)
[TLS]     0x001D X25519 fallback                    : PASS
[TLS]     HRR + cookie path                         : PASS
[RPM-V6]  Tag 278 + Tag 268 coexistence             : PASS
[RPM-V6]  64KB buffer (45KB hybrid OpenPGP packet)  : PASS
[RPM-V6]  PAYLOADSHA256 intact / corrupt-reject     : PASS
[RPM-V6]  Strict ascending header tag check         : PASS
[SYNC]    deb-pkg  --sync (isolated alt root)       : PASS (571 pkgs)
[SYNC]    rpm-pkg  --sync (isolated alt root)       : PASS (0 pkgs)
[SYNC]    arch-pkg --sync (isolated alt root)       : PASS (0 pkgs)
[CONFIG]  *_host=no isolation verified              : PASS
================================================================================
VERDICT: ALL CHECKS PASSED (13/13)
================================================================================
```

### Layer 0 Regression & Live Fedora 43 Trace
- `make -f Makefile.arch-utils TLS_HYBRID=1 test-layer0`: **29/29 Layer 0 tests passed** (Debian + RPM + Arch/ALPM + unified autocomplete).
- `ARCH_UTILS_TLS_TRACE=1 _install/bin/arch-utils --root=/tmp/... rpm-pkg --update`:
  - `[TLS-TRACE] host=dl.fedoraproject.org group=0x11EC (X25519MLKEM768) hrr=0`
  - Indexed **77,664** Fedora 43 packages cleanly into the isolated temp root.
