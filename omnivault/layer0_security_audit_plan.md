# Implementation Plan: Omnivault Layer 0 Security Architecture & 3-Pass Audit

## 1. Hard Guardrails & Scope
- **Pure ANSI C89 in Layer 0 (`arch-utils`)**: `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`, zero C++, zero external libraries, zero heap allocations in critical security/validation paths.
- **Hard Isolation**: `utility_tls13.c` and `utility_tls13.h` remain **100% untouched** (zero bytes modified).
- **Zero Regression**: `utility_defensive.c` remains intact as a compatibility shim so all 97+ exported modules continue compiling cleanly.
- **Plain-Text Output Only**: All test and audit harnesses emit pure plain text (zero JSON, zero ANSI escape codes when redirected).

---

## 2. Exact File & API Blueprint

### Stage 1: Portability, Error Codes, and Closed-Set FSM Fault Latch

#### 1.1 `utility_portable.h` (Extend)
Add strict ISO C89 compile-time assertion macro:
```c
#ifndef UTILITY_STATIC_ASSERT
#define UTILITY_STATIC_ASSERT_JOIN2(a, b) a##b
#define UTILITY_STATIC_ASSERT_JOIN(a, b) UTILITY_STATIC_ASSERT_JOIN2(a, b)
#define UTILITY_STATIC_ASSERT(cond, name) \
    typedef char UTILITY_STATIC_ASSERT_JOIN(utility_static_assert_, name)[(cond) ? 1 : -1]
#endif
```

#### 1.2 `utility_defensive.h` (Extend)
Append explicit security error codes to `utility_error_t` (preserving all existing numeric values):
```c
UTILITY_ERR_SEC_OVERFLOW       = -15,
UTILITY_ERR_SEC_TRAVERSAL      = -16,
UTILITY_ERR_SEC_SYMLINK_ESCAPE = -17,
UTILITY_ERR_SEC_BOMB_CAP       = -18,
UTILITY_ERR_SEC_FAULT_STATE    = -19,
UTILITY_ERR_SEC_PEERCRED       = -20
```

#### 1.3 `utility_state.h` / `utility_state.c` (Harden)
- Define `#define UTILITY_STATE_FAULT (-2)` as the terminal latch state.
- Add API:
  ```c
  int             utility_sm_is_faulted(const utility_sm_t *sm);
  void            utility_sm_latch_fault(utility_sm_t *sm, int error_code);
  utility_error_t utility_sm_step_strict(utility_sm_t *sm, int event);
  ```
- Behavior:
  - Once `sm->state == UTILITY_STATE_FAULT`, `utility_sm_can_step()` returns `0`, and both `utility_sm_step()` and `utility_sm_force_state()` immediately return `UTILITY_ERR_SEC_FAULT_STATE`.
  - Only explicit `utility_sm_reset()` clears the fault latch.
  - `utility_sm_step_strict()` automatically latches `UTILITY_STATE_FAULT` on any unexpected event or guard failure.

---

### Stage 2: Unified Layer 0 Security Module (`utility_security.h` / `utility_security.c`)

Pure ANSI C89, **zero heap allocations**, zero external libraries:

#### 2.1 Crypto & Memory Hygiene
```c
int  utility_sec_ct_memcmp(const void *a, const void *b, size_t n);
void utility_sec_zeroize(void *ptr, size_t n);
```
- Consolidate duplicated scrub loops in `utility_keccak.c`, `utility_mlkem768.c`, and `utility_tls13_hybrid.c` to call `utility_sec_zeroize()`.

#### 2.2 Checked Integer Arithmetic
```c
utility_error_t utility_sec_add_u64(uint64_t a, uint64_t b, uint64_t *out);
utility_error_t utility_sec_mul_u64(uint64_t a, uint64_t b, uint64_t *out);
utility_error_t utility_sec_add_size(size_t a, size_t b, size_t *out);
utility_error_t utility_sec_mul_size(size_t a, size_t b, size_t *out);
```
- Returns `UTILITY_ERR_SEC_OVERFLOW` on wraparound without performing undefined signed/unsigned overflow.

#### 2.3 Path & Archive Confinement Gate (Zero-Heap)
```c
#define UTILITY_SEC_MAX_SYMLINKS 128U
#define UTILITY_SEC_PATH_CAP     256U

typedef struct {
    char   paths[UTILITY_SEC_MAX_SYMLINKS][UTILITY_SEC_PATH_CAP];
    size_t count;
} utility_sec_symlink_table_t;

utility_error_t utility_sec_path_check(const char *path, size_t path_len);
void            utility_sec_symlink_init(utility_sec_symlink_table_t *tbl);
utility_error_t utility_sec_symlink_record(utility_sec_symlink_table_t *tbl,
                                           const char *link_path,
                                           const char *target);
utility_error_t utility_sec_symlink_check_entry(const utility_sec_symlink_table_t *tbl,
                                                const char *entry_path);
```
- `utility_sec_path_check()` rejects NUL-byte injection (`memchr`), leading `/`, `..` traversal components, and overlong paths (`UTILITY_ERR_SEC_TRAVERSAL`).
- `utility_sec_symlink_record()` + `utility_sec_symlink_check_entry()` catch mid-archive symlink swaps (e.g., symlink `a/b -> /etc` followed by entry `a/b/passwd`), returning `UTILITY_ERR_SEC_SYMLINK_ESCAPE`.
- Wire into archive extraction/audit paths (`utility_cpio.c` and `utility_tri_pkg_rpm.c`).

#### 2.4 Codec & Network Resource Caps
```c
typedef struct {
    uint64_t max_output_bytes;
    uint32_t max_ratio;        /* e.g. 100 = 100:1 max expansion */
    uint64_t max_window_bytes; /* e.g. 64 MiB max sliding window */
} utility_sec_codec_cap_t;

void            utility_sec_codec_cap_defaults(utility_sec_codec_cap_t *cap);
utility_error_t utility_sec_codec_check(const utility_sec_codec_cap_t *cap,
                                        uint64_t in_bytes,
                                        uint64_t out_bytes,
                                        uint64_t window_bytes);

typedef struct {
    size_t   max_header_line_len; /* e.g. 8192 B */
    uint64_t max_chunk_bytes;     /* e.g. 64 MiB */
    uint32_t max_redirects;       /* e.g. 5 */
} utility_sec_http_limits_t;

void            utility_sec_http_limits_defaults(utility_sec_http_limits_t *lim);
utility_error_t utility_sec_http_check_line(const utility_sec_http_limits_t *lim, size_t line_len);
utility_error_t utility_sec_http_check_chunk(const utility_sec_http_limits_t *lim, uint64_t chunk_len);
utility_error_t utility_sec_http_check_redirect(const utility_sec_http_limits_t *lim, uint32_t redirect_count);
```
- Returns `UTILITY_ERR_SEC_BOMB_CAP` when any codec or HTTP limit is exceeded.

#### 2.5 Kernel Credential Extractor (`SO_PEERCRED` / `SO_PEERSEC`)
```c
typedef struct {
    int32_t  pid;
    uint32_t uid;
    uint32_t gid;
    int      has_sec_label;
    char     sec_label[128];
} utility_sec_peercred_t;

utility_error_t utility_sec_get_peercred(int sock_fd, utility_sec_peercred_t *out);
```
- Pure C89 `getsockopt(sock_fd, SOL_SOCKET, SO_PEERCRED, ...)` with optional `SO_PEERSEC` read; returns `UTILITY_ERR_SEC_PEERCRED` on failure.

---

### Stage 3: Layer 1 / 2 C++20 Policy & FFI Enforcement (`omni_guard.*`, `omni_security.*`)

Strictly above `libarchutils.a` / `.so`:

#### 3.1 `omni_guard.h` / `omni_guard.cc`
- **RAII Scope Guards**:
  - `OmniFdGuard`: closes file descriptor on scope exit (`release()` to transfer ownership).
  - `OmniZeroizeGuard`: calls `utility_sec_zeroize(ptr, len)` on scope exit (even on exceptions).
  - `OmniTempDirGuard`: unlinks/removes temporary staging directory on failure unless `commit()` is called.
- **ABI Layout Locks (`static_assert`)**:
  - Compile-time `sizeof` and `offsetof` assertions on `echelon_shm_entry_t`, `echelon_shm_buffer_t`, `echelon_fd_msg_t`, `utility_rpm_sig_info_t`, and `utility_tri_cfg_t`.
- **`noexcept` FFI Gates**:
  - `extern "C"` wrappers marked `noexcept` that catch `...` and translate C++ failures into `utility_error_t` codes.

#### 3.2 `omni_security.h` / `omni_security.cc`
- `omni_sec_eval_broker_policy(const utility_sec_peercred_t *cred, const char *conf_path, const char *verb)` (`SO_PEERCRED` rule check against `/etc/omnivault/broker.conf`).
- `omni_sec_check_host_isolation(const utility_tri_cfg_t *cfg, utility_distro_id_t distro, const char *target_root)` (enforces `deb_host`, `rpm_host`, `arch_host`).
- `omni_sec_drop_capabilities()` (Linux `prctl(PR_SET_NO_NEW_PRIVS, 1, ...)` + capability drop).
- `omni_sec_audit_log(FILE *out, const utility_sec_peercred_t *cred, const char *verb, const char *result)` (single-line plain-text audit entry).

---

### Stage 4: Three-Pass Verification & Export Propagation

#### Pass 1 — ASan + UBSan Sanitizer Sweep
Compile and run existing suites with `-fsanitize=address,undefined -fno-omit-frame-pointer`:
- `test-layer0` (29 tests)
- `test-tls13-hybrid` (43 KATs)
- `test-rpm-v6` (4 RPM v6 checks)
- `test-titan-dag` (Echelon C++20)
Fix any flagged UB, alignment, signed-shift, or OOB issues.

#### Pass 2 — Adversarial Corpus + FFI + Symbol Hygiene
- `omnivault/test_layer0_security.c` (strict C89, `SEC-01`..`SEC-06`):
  - `SEC-01`: `ct_memcmp` & volatile `zeroize`
  - `SEC-02`: checked integer overflow guards (`u64` & `size_t`)
  - `SEC-03`: path traversal (`../`), absolute path, NUL injection, and mid-archive symlink-swap rejection
  - `SEC-04`: codec bomb caps (DEFLATE / XZ / ZSTD)
  - `SEC-05`: HTTP chunk/redirect/line caps + `UTILITY_STATE_FAULT` terminal latch
  - `SEC-06`: `SO_PEERCRED` over `socketpair(AF_UNIX, SOCK_STREAM, 0, sv)`
- `omnivault/test_omni_ffi_guard.cc` (C++20, `SEC-07`):
  - `static_assert` ABI checks, `noexcept` FFI gate exception translation, and RAII `OmniZeroizeGuard` verification.
- `nm -u` symbol hygiene check on `_install/lib/libarchutils.a` (`SEC-08`).
- Unified runner `omnivault/test_layer0_security_audit.sh` emitting the exact 11/11 plain-text report to stdout and `layer0_security_audit_results.txt`.

#### Pass 3 — Export & Downstream Propagation
- Wire `utility_security.c/.h`, `test_layer0_security.c`, `test_layer0_security_audit.sh`, `omni_guard.*`, and `omni_security.*` into `Makefile`, `Makefile.arch-utils`, `Makefile.echelon`, `Makefile.runepkg`, `Makefile.util_dvf`, `Makefile.pacfiend`, and `export_>_*.sh`.
- Run `make export-all` and verify 0-warning builds across all 5 downstream repos with both `TLS_HYBRID=0` and `TLS_HYBRID=1`.
