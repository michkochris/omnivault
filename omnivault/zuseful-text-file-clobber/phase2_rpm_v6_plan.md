# Implementation Plan: Phase 2 RPM v6 Hardening, Host `--sync` Contract & Unified Plain-Text Verification Suite

## 1. Goal & Scope

Building on the completed **Phase 1** Pure C89 Hybrid Post-Quantum TLS 1.3 stack (`utility_keccak.c`, `utility_mlkem768.c`, `utility_tls13_hybrid.c`, `test_tls13_hybrid.c`), this plan covers:

1. **Phase 2 — RPM v6 Hardening (`utility_tri_pkg_rpm.c` / `utility_tri_pkg.h`)**: Dual-signature coexistence, 64 KB OpenPGP v6 hybrid buffer capacity, header-only payload SHA-256 verification, and strict ascending header tag validation.
2. **CLI & Config Contract (`--update` vs `--sync`, `*_host` boundaries)**: Decouple remote repo `--update` from host installed-package `--sync` across `deb-pkg`, `rpm-pkg`, and `arch-pkg`, reusing existing groundwork from `runepkg_host.c`, `util_dvf_db.c`, and `pacfiend_db.c`, while strictly honoring `deb_host`/`dpkg_host`, `rpm_host`, and `arch_host`/`pacman_host` isolation toggles.
3. **Unified Plain-Text Verification Suite (13/13 Checks)**: A single C89 + shell harness verifying Phase 1 (PQC TLS 1.3), Phase 2 (RPM v6), and isolated alternate-root `--sync` + config isolation, emitting clean plain-text proof (no JSON, no ANSI escape codes when redirected).

---

## 2. Phase 2: RPM v6 Hardening (`utility_tri_pkg_rpm.c` & `utility_tri_pkg.h`)

### 2.1 Dual-Signature Coexistence (Tag 278 + Tag 268)
- **Files:** `utility_tri_pkg.h`, `utility_tri_pkg_rpm.c`
- Extend `utility_rpm_sig_info_t` (preserving all existing fields for ABI stability):
  - `int has_openpgp_v6_sig;` — set when `RPMSIGTAG_OPENPGP` (278, `RPM_TYPE_STRING_ARRAY`) is present.
  - `uint32_t openpgp_sig_count;` — number of OpenPGP signature packets in Tag 278.
  - `uint32_t openpgp_sig_bytes;` — total byte length of Tag 278 packet data.
  - `int has_legacy_rsa_sig;` — set when `RPMSIGTAG_RSA` (268) is present.
  - `uint32_t legacy_rsa_sig_bytes;` — byte length of Tag 268 payload.
  - `char payload_sha256[65];` and `char payload_sha256_alt[65];` — extracted from immutable main header tags 5092 / 5097.
- Keep `has_pgp_sig = 1` whenever any OpenPGP/RSA/DSA/PGP tag is present.
- In `rpm_parse_metadata_fd()`, parse both Tag 278 and Tag 268 independently so dual-signed RPM v6 packages track both simultaneously without either overwriting the other.

### 2.2 64 KB Keyring / Signature Packet Buffer Capacity
- **File:** `utility_tri_pkg_rpm.c`
- Define `#define RPM_OPENPGP_BUF_CAP 65536U` (64 KB) for OpenPGP v6 hybrid signature / keyring inspection buffers (accommodating ~42–45 KB ML-DSA-87 + Ed448 hybrid certificates and packets without truncation or overflow).
- Validate each `RPM_TYPE_STRING_ARRAY` entry under `RPMSIGTAG_OPENPGP` (278) against the signature header store bounds and `RPM_OPENPGP_BUF_CAP` (allowing up to 64 KB per packet and rejecting truncated/unterminated strings cleanly with `UTILITY_ERR_PROTOCOL`).

### 2.3 Header-Only Payload Digest Verification (`5092` / `5097`)
- **File:** `utility_tri_pkg_rpm.c`
- Add immutable header tag constants:
  - `#define RPMTAG_PAYLOADSHA256    5092U` (compressed payload SHA-256 hex digest)
  - `#define RPMTAG_PAYLOADSHA256ALT 5097U` (uncompressed payload SHA-256 hex digest)
- Extract both strings in `rpm_parse_metadata_fd()` (validating 64-hex-char format when non-empty).
- Add a pure C89 streaming verifier helper `rpm_verify_payload_sha256(pkg_path, &meta)`:
  - When `payload_sha256` (5092) is present: seek to `meta.payload_offset` and stream the remaining payload bytes through `utility_sha256_sink_t` (`utility_stream_pump_to_sink`) to verify exact SHA-256 match. Reject any 1-byte corruption.
  - When `payload_sha256_alt` (5097) is present and `5092` is absent (or in addition when verifying decompressed payloads): stream through `utility_fluxmatter_open_decompress` into `utility_sha256_sink_t` and verify exact match.
- Invoke `rpm_verify_payload_sha256()` in `rpm_install_primitive()` (Gate 3) and expose a testable `utility_tri_pkg_rpm_inspect_ex(const char *filepath, utility_rpm_sig_info_t *out_info, int verify_payload)` helper for `test_rpm_v6.c`.

### 2.4 Strict Ascending Header Tag Enforcement
- **File:** `utility_tri_pkg_rpm.c`
- In `rpm_parse_metadata_fd()`, enforce strictly ascending tag order (`tag > prev_tag` for `i > 0`) across the immutable main header index table (and signature header index table) per the RPM v6 specification.
- Return `UTILITY_ERR_PROTOCOL` immediately if any tag is out-of-order (`tag <= prev_tag`).

---

## 3. CLI Contract (`--update` vs `--sync`) & Config Isolation (`*_host`)

### 3.1 Config Key Compatibility & Isolation Guardrails
- **Files:** `utility_config.h`, `utility_config.c`, `arch-utils-config`
- In `utility_tri_cfg_set_kv()`:
  - Accept `deb_host` as an alias for `dpkg_host`, `rpm_host`, and `arch_host` as an alias for `pacman_host` (keeping full backward compatibility with existing `dpkg_host` / `rpm_host` / `pacman_host` keys).
  - Accept `yes`/`no` alongside `auto`/`none` values.
- Add `int utility_tri_cfg_host_sync_enabled(const utility_tri_cfg_t *cfg, utility_distro_id_t distro)` in `utility_config.c`:
  - Returns `1` for `yes` / `auto` / `1` / `true`.
  - Returns `0` for `no` / `none` / `0` / `false`.
- **Hard Isolation Contract:**
  - Layer 0 **never** writes to `/var/lib/dpkg`, `/var/lib/rpm`, or `/var/lib/pacman`.
  - When `*_host=no` (or `none`), automatic host-root sync/persistent tracking is disabled; all operations remain strictly isolated inside the configured `install_dir` or explicit `--root=<dir>`.
  - When an explicit alternate `--root=<dir>` is active, DB paths automatically re-anchor inside `<root>/<arch_utils_db>/{deb,rpm,arch}` (existing `utility_tri_cfg_resolve_paths` behavior), ensuring host `/srv/lib` and host native DBs are never touched.
  - When `*_host=yes` (or `auto`), automatic persistent tracking applies **only** to that specific distro backend.

### 3.2 Separating `--update` from `--sync`
- **Files:** `arch_utils_main.c`, `utility_tri_pkg.h`, `utility_tri_pkg.c`, `utility_tri_pkg_deb.c`, `utility_tri_pkg_rpm.c`, `utility_tri_pkg_alpm.c`
- **Batch Store Helper:** Add `utility_tri_pkg_record_installed_batch(const utility_repo_paths_t *paths, const utility_installed_record_t *records, size_t count)` in `utility_tri_pkg.c` to merge and atomically commit host-synced packages into `installed_pkg.bin` + `installed_autocomplete.bin` in a single pass (`O(N log N)` instead of `O(N^2)`).
- **VTable Extension:** Add `sync_host` callback to `utility_tri_repo_ops_t` and dispatcher `utility_tri_pkg_sync_host(cfg, distro, &out_pkg_count)`:
  - **`deb-pkg` (`utility_tri_pkg_deb.c`)**: Reuse the `/var/lib/dpkg/status` stanza parser pattern from `runepkg_host.c` (read-only parse of `Package:`, `Status: ... installed`, `Version:`, `Architecture:`). Returns 0 packages cleanly if `/var/lib/dpkg/status` is absent.
  - **`rpm-pkg` (`utility_tri_pkg_rpm.c`)**: Reuse the read-only host RPM import pattern from `util_dvf_db.c` (`rpm -qa --qf '%{NAME}|%{VERSION}|%{RELEASE}|%{ARCH}\n' 2>/dev/null` when `rpm` exists; clean 0-package no-op if absent).
  - **`arch-pkg` (`utility_tri_pkg_alpm.c`)**: Reuse the `/var/lib/pacman/local/*/desc` flat-file parser from `pacfiend_db.c` (`%NAME%`, `%VERSION%`, `%ARCH%`; clean 0-package no-op if absent).
- **CLI Dispatch (`arch_utils_main.c`):**
  - `--update` / `update [file]` -> remote repo metadata sync (`ops->sync_index` or `ops->index_from_file`).
  - `--sync` / `sync` -> host installed-package read-only import into the resolved target root's hybrid binary DB (`ops->sync_host`), printing the synced package count and target `installed_pkg.bin` path. Update `--help` text so the two subcommands are clearly documented and distinct.

---

## 4. Phase 1 Tracing & Unified Plain-Text Verification Suite

### 4.1 TLS Group Tracing for Live Repo Syncs
- **File:** `utility_tls13_hybrid.c`
- When `ARCH_UTILS_TLS_TRACE=1` is set in the environment, emit a single plain-text diagnostic line to `stderr` upon handshake completion:
  `[TLS-TRACE] host=<sni> group=0x11EC (X25519MLKEM768) hrr=<0|1>` (or `0x001D (X25519)` on classical fallback).
- Zero output change when `ARCH_UTILS_TLS_TRACE` is unset.

### 4.2 Dedicated RPM v6 C89 Test Harness (`omnivault/test_rpm_v6.c`)
- Strict C89 (`-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`), zero external dependencies.
- Generates synthetic `.rpm` binaries in a temp directory and verifies:
  1. **Dual-signature coexistence**: Tag 278 (`RPMSIGTAG_OPENPGP`) + Tag 268 (`RPMSIGTAG_RSA`) both detected and populated in `utility_rpm_sig_info_t`.
  2. **64 KB buffer**: Synthetic 45 KB OpenPGP v6 hybrid packet inside Tag 278 accepted cleanly without truncation or overflow.
  3. **Header-only payload SHA-256**: `RPMTAG_PAYLOADSHA256` (5092) and `RPMTAG_PAYLOADSHA256ALT` (5097) pass on intact `.rpm` and reject a 1-byte corrupted payload.
  4. **Strict ascending header tags**: Out-of-order header tag index rejected with `UTILITY_ERR_PROTOCOL`.

### 4.3 Unified 13-Check Plain-Text Runner (`omnivault/test_hybrid_rpm_suite.sh`)
- Builds `arch-utils` with `TLS_HYBRID=1`, `test_tls13_hybrid`, and `test_rpm_v6` under strict C89 flags (verifying 0 warnings).
- Executes all 13 checks safely against an isolated temp alternate root (`/tmp/arch_utils_verify_$$`):
  - `[BUILD]` `TLS_HYBRID=1 | arch-utils | C89 strict | 0 warnings`
  - `[KAT]` FIPS 202/203 (43/43)
  - `[TLS]` `0x11EC X25519MLKEM768` (Cloudflare/Fedora) + `arch-utils rpm-pkg --update` trace check
  - `[TLS]` `0x001D X25519` fallback
  - `[TLS]` HRR + cookie path (via local OpenSSL 3.5+ when available)
  - `[RPM-V6]` Tag 278 + Tag 268 coexistence
  - `[RPM-V6]` 64KB buffer (45KB hybrid OpenPGP packet)
  - `[RPM-V6]` PAYLOADSHA256 intact / corrupt-reject
  - `[RPM-V6]` Strict ascending header tag check
  - `[SYNC]` `deb-pkg --sync` (isolated alt root)
  - `[SYNC]` `rpm-pkg --sync` (isolated alt root)
  - `[SYNC]` `arch-pkg --sync` (isolated alt root)
  - `[CONFIG]` `*_host=no` isolation verified (confirms host `/srv/lib` and native DBs untouched)
- Emits pure plain text (zero JSON, zero ANSI escape codes) and ends with:
  `VERDICT: ALL CHECKS PASSED (13/13)`
- Also wire `make test-rpm-v6` and `make test-hybrid-suite` into `Makefile` and `Makefile.arch-utils`.

---

## 5. Verification Plan

After implementation, we will run the full build and 13-check plain-text verification suite on your Linux/WSL environment and capture the exact plain-text report for you to inspect and paste into other Gemini conversations.
