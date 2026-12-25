# Walkthrough: Omnivault Layer 0 Security Architecture & Usability Balance

## 1. What Was Built

### Stage 1 — Portability, Error Taxonomy & Closed-Set FSM Fault Latch
- **`utility_portable.h`**: Added C89-safe `UTILITY_STATIC_ASSERT(cond, name)`.
- **`utility_defensive.h`**: Added explicit `UTILITY_ERR_SEC_*` codes (`OVERFLOW`, `TRAVERSAL`, `SYMLINK_ESCAPE`, `BOMB_CAP`, `FAULT_STATE`, `PEERCRED`) while keeping `utility_defensive.c` intact as a compatibility shim.
- **`utility_state.h` / `utility_state.c`**: Added `UTILITY_STATE_FAULT (-2)` terminal latch (`utility_sm_is_faulted`, `utility_sm_latch_fault`, `utility_sm_step_strict`). Once faulted, `utility_sm_step()` and `utility_sm_force_state()` refuse further transitions with `UTILITY_ERR_SEC_FAULT_STATE` until an explicit `utility_sm_reset()`.

### Stage 2 — Unified Layer 0 Security Module (`utility_security.h` / `utility_security.c`)
Pure ANSI C89 (`-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`), **zero heap allocations**, **zero external libraries**, with `#define _GNU_SOURCE` at line 1 for `SO_PEERCRED`:
- **Crypto & Memory Hygiene**: `utility_sec_ct_memcmp()` and volatile `utility_sec_zeroize()`, consolidating duplicated scrub loops in `utility_keccak.c`, `utility_mlkem768.c`, and `utility_tls13_hybrid.c` (while keeping `utility_tls13.c` and `utility_tls13.h` 100% untouched).
- **Checked Integer Arithmetic**: `utility_sec_add_u64`, `utility_sec_mul_u64`, `utility_sec_add_size`, `utility_sec_mul_size`.
- **Path & Archive Confinement**: `utility_sec_path_check()` (blocks `../`, leading `/`, NUL-byte injection) and zero-heap `utility_sec_symlink_table_t` (`UTILITY_SEC_MAX_SYMLINKS = 512U`, failing closed if full) catching mid-archive symlink swaps.
- **Codec & HTTP Resource Caps**: `utility_sec_codec_cap_t` (max output bytes, max ratio with 1 MiB floor, max sliding window) and `utility_sec_http_limits_t` (header line length, chunk size, redirect count).
- **Kernel Credential Extractor**: `utility_sec_get_peercred()` reading `SO_PEERCRED` (and optional `SO_PEERSEC` label).

### Stage 3 — Layer 1 / 2 C++20 Policy & FFI Enforcement
Strictly above `libarchutils.a` / `.so`:
- **`omni_guard.h` / `omni_guard.cc`**: `noexcept` `extern "C"` FFI gates, RAII scope guards (`OmniFdGuard`, `OmniZeroizeGuard`, `OmniTempDirGuard`), and compile-time `static_assert` ABI layout locks on `echelon_fd_msg_t`, `echelon_shm_entry_t`, `echelon_shm_buffer_t`, `utility_rpm_sig_info_t`, `utility_tri_cfg_t`, `utility_pkg_record_t`, and `utility_installed_record_t`.
- **`omni_security.h` / `omni_security.cc`**: `SO_PEERCRED` broker policy evaluator, `*_host` isolation enforcement, `PR_SET_NO_NEW_PRIVS` capability drop, and single-line plain-text audit logging.

---

## 2. Verification Results (11/11 Security Audit)

Saved to `omnivault/omnivault/layer0_security_audit_results.txt`:
```text
[BUILD]   arch-utils + Layer 0 Security (C89 strict) : PASS (0 warnings)
[ASAN]    test-layer0 / test-tls13-hybrid / rpm-v6   : PASS (0 errors)
[UBSAN]   test-layer0 / test-tls13-hybrid / rpm-v6   : PASS (0 errors)
[SEC-01]  ct_memcmp & volatile zeroize               : PASS
[SEC-02]  Checked integer overflow guards            : PASS
[SEC-03]  Path traversal & symlink-swap rejection    : PASS
[SEC-04]  Codec bomb caps (DEFLATE / XZ / ZSTD)      : PASS
[SEC-05]  HTTP/TLS STATE_FAULT terminal latch        : PASS
[SEC-06]  SO_PEERCRED kernel credential extractor    : PASS
[SEC-07]  C89 <-> C++20 FFI static_assert & noexcept : PASS
[SEC-08]  nm -u symbol hygiene (libarchutils.a)      : PASS
================================================================================
VERDICT: ALL LAYER 0 SECURITY CHECKS PASSED (11/11)
================================================================================
```

---

## 3. Guarding Against "Too Much Security" Breaking Layer 0 Package Managers

Security controls that are too rigid can break completely legitimate Debian, Fedora, and Arch packages. Here are the **6 real-world usability hazards** to watch out for—and how this implementation avoids tripping over them:

### 1. Legitimate Relative (`../`) and Absolute (`/usr/...`) Symlinks in Real Packages
- **The risk:** Real distro packages (`libc6`, `openssl`, `tzdata`, `ca-certificates`, `bash`) routinely contain symlinks like `/bin/sh -> /usr/bin/dash` or `/usr/lib/x86_64-linux-gnu/libfoo.so -> ../../lib/x86_64-linux-gnu/libfoo.so.1`, and `tzdata`/`ca-certificates` can contain **hundreds** of symlinks.
- **How we stay usable:**
  - `UTILITY_SEC_MAX_SYMLINKS` is set to `512U` (not `128U`), and `utility_sec_symlink_record()` is currently a **strict opt-in confinement primitive** rather than blindly rejecting every `..` or `/` symlink target during normal `.deb`/`.rpm`/`.pkg.tar.*` installs.
  - **Rule for future wiring:** If you wire symlink-target validation directly into distro extraction, resolve the symlink target *lexically inside `target_root`* (allow `../` as long as it doesn't escape above `target_root`, and rewrite absolute targets relative to `target_root`) instead of banning `..` or leading `/` outright.

### 2. Decompression Caps on Huge or Sparse Legitimate Packages
- **The risk:** Packages like `linux-firmware`, `llvm`, `texlive`, or `gcc` can easily exceed `256 MiB` uncompressed, and sparse/zero-heavy archives (or tiny metadata files) can legitimately exceed `200:1` compression ratios.
- **How we stay usable:**
  - `utility_sec_codec_cap_t` is **configurable per caller** (not hardcoded as a tiny ceiling inside `utility_xz.c`/`utility_zstd.c`) and enforces a **1 MiB output floor** before applying the ratio check so small highly-compressible control/metadata archives never false-positive.
  - **Rule for future wiring:** Allow a config/CLI override (e.g., `--max-extract-mb` or higher cap for large repo packages) if you enforce bomb caps during full package extraction.

### 3. Legacy RPM v4 Packages vs. Strict Ascending Tag Order
- **The risk:** RPM v6 and Fedora 43+ packages strictly sort header tags in ascending order, which `rpm_parse_metadata_fd()` now enforces. However, a few legacy pre-v6 `.rpm` packages (older RHEL 7/8 or third-party vendor RPMs) place `RPMTAG_HEADERIMMUTABLE (63)` at the very end of the index table.
- **How we stay usable:** All modern Fedora/RHEL 10+ packages pass cleanly; if you ever need to install legacy vendor RPM v4 packages, you can explicitly allow tag `63` in the final index slot without weakening the rest of the check.

### 4. HTTP Redirect Chains & Large CDN Headers on Real Mirrors
- **The risk:** Fedora MirrorManager / Metalink and Arch/Debian mirrors often redirect 2–4 times across CDNs and return large `Set-Cookie` or `Content-Security-Policy` headers.
- **How we stay usable:** Defaults are `max_header_line_len = 8192`, `max_chunk_bytes = 64 MiB`, `max_redirects = 5`. Don't tighten these further (especially `max_redirects < 5` or `max_header_line_len < 8192`) or mirror syncs will fail on real mirrors.

### 5. `UTILITY_STATE_FAULT` Latch vs. Transient Network Retries
- **The risk:** Latching `UTILITY_STATE_FAULT` on a hostile/corrupted TLS or HTTP frame is great, but latching it on a transient `EINTR` or a retryable mirror `503 Service Unavailable` would prevent falling back to a secondary mirror.
- **How we stay usable:** Only latch `UTILITY_STATE_FAULT` on **protocol violations / invalid state transitions** (never on transient socket `EINTR`/`EAGAIN` or HTTP 5xx retries), and call `utility_sm_reset()` when starting a fresh connection to a fallback mirror.

### 6. `PR_SET_NO_NEW_PRIVS` Blocking `sudo` / `omni-sudo`
- **The risk:** Once `omni_sec_drop_capabilities()` sets `PR_SET_NO_NEW_PRIVS`, the process and all its children can never gain privileges via `setuid` binaries (`sudo`, `su`, `omni-sudo`).
- **How we stay usable:** Only call `omni_sec_drop_capabilities()` inside unprivileged parser/worker processes—never in a parent CLI process that still needs to invoke a privilege-escalation helper.
