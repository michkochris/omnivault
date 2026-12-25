# Implementation Plan: Pure C89 Hybrid Post-Quantum TLS 1.3 (`X25519MLKEM768`)

## 1. Objective & Safety Guarantee

Add standards-compliant **RFC 10024 (`X25519MLKEM768`) + NIST FIPS 203 (ML-KEM-768)** hybrid post-quantum key exchange to Omnivault's Layer 0 pure ANSI C89 transport stack so `arch-utils`, `util_dvf`, `pacfiend`, `runepkg`, and `omnivault` can negotiate PQC TLS 1.3 with Red Hat / Fedora 43+ / RHEL 10+ / Cloudflare endpoints while falling back cleanly to classical `X25519` mirrors.

**Hard Isolation Guarantee:**
- `omnivault/utility_tls13.c` and `omnivault/utility_tls13.h` remain **100% untouched** (zero bytes modified).
- Default builds (`TLS_HYBRID=0`) continue compiling the proven classical `utility_tls13.c` baseline identically to today.
- Opting in with `make TLS_HYBRID=1` swaps in `utility_tls13_hybrid.c` cleanly across the master Makefile and all five plug-in repo Makefiles, with zero duplicate-symbol conflicts—even when toggling `TLS_HYBRID=0` and `TLS_HYBRID=1` back-to-back without `make clean`.
- All outputs remain staged in `_install/` with zero symlinks and zero external cryptographic libraries.

---

## 2. High-Level Architecture

```text
                +---------------------------------------------------+
                |        Omnivault / Plug-In Makefiles              |
                |   TLS_HYBRID=0 (default)   |   TLS_HYBRID=1       |
                +----------------------------+----------------------+
                             |                          |
                             v                          v
                  +--------------------+     +------------------------+
                  |  utility_tls13.c   |     | utility_tls13_hybrid.c |
                  |  (UNMODIFIED C89)  |     | RFC 10024 + HRR + 0x1D |
                  +--------------------+     +-----------+------------+
                             |                           |
                             |             +-------------+-------------+
                             |             |                           |
                             |             v                           v
                             |    +------------------+       +------------------+
                             |    | utility_mlkem768 |       |  utility_keccak  |
                             |    | FIPS 203 C89     |------>| Keccak-f[1600]   |
                             |    | keygen / decaps  |       | SHA3 / SHAKE     |
                             |    +------------------+       +------------------+
                             |                                         |
                             +-------------------+---------------------+
                                                 v
                                       +--------------------+
                                       |  utility_tls13.h   |
                                       |  utility_net.c     |
                                       +--------------------+
```

---

## 3. Phase 1: Hybrid Post-Quantum TLS 1.3 (Immediate Implementation)

### 3.1 Module 1 — `utility_keccak.h` / `utility_keccak.c` (FIPS 202 Sponge Engine)
Pure ANSI C89 (`-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`), zero dynamic memory allocation:
- **64-bit Portability:** Uses `uint64_t` and `UTILITY_U64_C(hi, lo)` already defined in `utility_portable.h` (zero `ULL` suffixes under `-Wpedantic`).
- **Core Permutation:** Complete 24-round `Keccak-f[1600]` (`Theta`, `Rho`, `Pi`, `Chi`, `Iota`) with little-endian lane load/store helpers.
- **Sponge Primitives Exposed:**
  | Function | Rate (bytes) | Domain Sep | Role in FIPS 203 |
  | :--- | :---: | :---: | :--- |
  | `utility_sha3_256` | 136 | `0x06` | `H(ek)` digest |
  | `utility_sha3_512` | 72 | `0x06` | `G(m \|\| H(ek))` seed expansion |
  | `utility_shake128` (init/absorb/finalize/squeeze) | 168 | `0x1F` | `XOF` matrix `A_hat` rejection sampling |
  | `utility_shake256` (init/absorb/finalize/squeeze) | 136 | `0x1F` | `PRF(s, b)` noise & `J(z \|\| ct)` implicit rejection |
- **Critical Padding Guard (`pos == rate - 1`):** Finalization MUST apply XOR (`^=`) for both the domain separator (`0x06` / `0x1F`) at `pos` AND the closing pad bit `0x80` at `rate - 1` (never assignment `=`), ensuring `pos == rate - 1` folds cleanly to `0x86` / `0x9F` on the final byte.
- **Stateful Incremental XOF Squeezing:** `utility_keccak_ctx_t` tracks `squeeze_pos` (within `[0, rate)`) and `finalized` state across repeated calls to `utility_shake128_squeeze()` / `utility_shake256_squeeze()`, permuting with `keccak_f1600()` whenever `squeeze_pos == rate`. This guarantees exact byte continuity for repeated 3-byte `SampleNTT` pulls that routinely span 2–3 168-byte SHAKE-128 blocks.
- **Zeroization:** Volatile byte scrub of sponge state buffers after finalization.

### 3.2 Module 2 — `utility_mlkem768.h` / `utility_mlkem768.c` (NIST FIPS 203 Final)
Strict FIPS 203 parameter set (`k=3, n=256, q=3329, eta1=2, eta2=2, du=10, dv=4`), zero heap allocations, constant-time secret handling:
- **Sizes:** `EK = 1184 B`, `DK = 2400 B`, `CT = 1088 B`, `SS = 32 B`.
- **Constant-Time Math:**
  - Signed Montgomery reduction (`R = 2^16`, `q^-1 = -3327 mod 2^16`) and Barrett reduction (`v = 20159`) with zero secret-dependent branches.
  - Precomputed 128-entry Montgomery `zetas` table, Cooley-Tukey forward NTT, Gentleman-Sande inverse NTT, and degree-2 basecase polynomial multiplication (`basemul`).
  - Constant-time division-free `Compress_d` / `Decompress_d` (`d = 1, 4, 10`) using integer reciprocal multiplication (verified exhaustively across all `x in [0, 3328]`).
  - `SampleNTT` (`SHAKE-128(rho || j || i)` — exact FIPS 203 column-then-row byte order, consuming streaming 3-byte XOF chunks via `utility_shake128_squeeze`) and `CBD_eta2` (`SHAKE-256`).
- **FIPS 203 Validation & Implicit Rejection:**
  - `ByteDecode_12` modulus check rejecting any public key coefficient `>= 3329` (FIPS 203 Section 7.2).
  - Decapsulation (`Algorithm 18`): verifies `H(ek) == h`, decrypts `m'`, re-encrypts `ct'` via deterministic `K-PKE.Encrypt`, computes `K_bar = SHAKE256(z || ct)`, and uses constant-time `cmov` on `ct == ct'` to select `K'` vs `K_bar` without branching.
- **Public API:**
  - `utility_mlkem768_keygen(ek, dk, rand64)` + deterministic `utility_mlkem768_keygen_internal(ek, dk, d, z)` for KATs.
  - `utility_mlkem768_encaps_internal(ct, ss, ek, m)` (used by FO re-encryption and KATs).
  - `utility_mlkem768_decaps(ss, ct, dk)`.
  - Volatile scrubbing of all stack polynomial vectors and secret keys before returning.

### 3.3 Module 3 — `utility_tls13_hybrid.c` (Drop-In RFC 10024 TLS 1.3 Driver)
Implements the identical `utility_tls13.h` ABI (`g_utility_tls13_driver`, `utility_tls13_register_default`, HKDF, X25519, AEAD) while leaving `utility_tls13.c` untouched:

```text
  RFC 10024 Wire & Key Schedule Layout (ML-KEM-768 ALWAYS FIRST)

  ClientHello key_share (0x0033) — Dual Offer (Zero-HRR PQC + Classical):
  +-----------------------+-----------------------------------+-------------------+
  | Entry 1: Group 0x11EC | ML-KEM-768 ek (1184 B) | X25519   | Entry 2: 0x001D   |
  | Length: 1216 (0x04C0) |                        | pub (32) | X25519 pub (32 B) |
  +-----------------------+-----------------------------------+-------------------+

  ServerHello key_share (0x0033) — Hybrid Response:
  +-----------------------+-----------------------------------+
  | Group: 0x11EC         | ML-KEM-768 ct (1088 B) | X25519   |
  | Length: 1120 (0x0460) |                        | pub (32) |
  +-----------------------+-----------------------------------+

  HKDF-Extract Input Keying Material (Z):
  +--------------------------------+--------------------------------+
  | ML-KEM-768 Shared Secret (32B) | X25519 Shared Secret (32B)     |  --> 64 B IKM
  +--------------------------------+--------------------------------+
  (If server picks 0x001D fallback: 32 B X25519 shared secret IKM)
```

Key protocol upgrades over classical `utility_tls13.c`:
1. **Expanded Buffers & Multi-Segment TCP I/O:** `ch_buf[4096]` safely holds the ~1,390-byte dual-offer `ClientHello` plus SNI/cookie extensions; existing `tls_send_all` and `tls_recv_exact` handle TCP segmentation cleanly across >1460 B MSS boundaries.
2. **`supported_groups (0x000A)`:** Advertises `[0x11EC (X25519MLKEM768), 0x001D (x25519)]` in priority order.
3. **Full HelloRetryRequest (HRR) State Machine (RFC 8446 §4.1.3 & §4.4.1):**
   - Detects the 32-byte HRR magic `ServerHello.random`.
   - Extracts requested `selected_group` (`0x11EC` or `0x001D`) and optional `cookie` extension (`0x002C`).
   - Replaces the transcript with synthetic `message_hash` (`0xFE, 0x00, 0x00, 0x20, SHA256(CH1)`), hashes HRR, rebuilds `CH2` with only the requested key share + cookie, and completes the handshake (capped at 1 HRR).
4. **Negotiated Group Introspection:** Tracks the negotiated group (`0x11EC` vs `0x001D`) and exposes `utility_tls13_hybrid_last_group()` for verification diagnostics without altering `utility_tls13.h`.
5. **Secret Scrubbing:** Volatile zeroization of the 2,400-byte `mlkem_dk`, 32-byte `x25519_priv`, 64-byte hybrid `Z`, and all HKDF traffic secrets on every exit path.

### 3.4 Build System & Exporter Integration (`TLS_HYBRID ?= 0`)
Wired cleanly across all 6 Makefiles (`Makefile`, `Makefile.arch-utils`, `Makefile.echelon`, `Makefile.pacfiend`, `Makefile.runepkg`, `Makefile.util_dvf`) and `omni_build_columns.sh`:
- `TLS_HYBRID ?= 0` default everywhere.
- `TLS_EXCLUDE := $(if $(filter 1,$(TLS_HYBRID)),utility_tls13.c,utility_tls13_hybrid.c)` filters out the inactive driver in wildcard Makefiles (`Makefile.arch-utils`, `Makefile.pacfiend`, `Makefile.util_dvf`).
- `TLS_DRIVER_SRC := $(if $(filter 1,$(TLS_HYBRID)),utility_tls13_hybrid.c,utility_tls13.c)` selects the active driver in explicit-list Makefiles (`Makefile`, `Makefile.echelon`, `Makefile.runepkg`, and `omni_build_columns.sh`).
- **Ghost-Member Archive Protection (`rm -f $@` before `ar rcs`):** Every static library recipe (`libarchutils.a`, `libutil_dvf.a`) runs `rm -f $@ && $(AR) rcs $@ ...` so toggling between `TLS_HYBRID=0` and `TLS_HYBRID=1` without `make clean` can never leave an orphaned `utility_tls13.*.o` or `utility_tls13_hybrid.*.o` inside the archive.
- **Compile-Stamp Toggle Protection:** Master `Makefile` checks `TLS_HYBRID` state when refreshing `.compile.stamp` so `make && make TLS_HYBRID=1` always recompiles/links cleanly.
- `utility_keccak.c` and `utility_mlkem768.c` are Layer 0 modules automatically copied by `export_>_*.sh` (`utility_*.c` / `utility_*.h` globs).

### 3.5 Verification Harness (For Your Linux/WSL Host)
Since this workspace container does not include a host C compiler, we will deliver a ready-to-run verification suite for your Linux/WSL machine:
1. **`omnivault/test_tls13_hybrid.c`** (strict `-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef`):
   - **FIPS 202 CAVP KATs & Edge Cases:**
     - SHA3-256, SHA3-512, SHAKE-128, SHAKE-256 on empty, `"abc"`, and multi-block inputs.
     - Explicit `pos == rate - 1` padding boundary tests (135-byte SHA3-256, 71-byte SHA3-512, 167-byte SHAKE-128, 135-byte SHAKE-256).
     - Incremental XOF squeeze continuity test: verifies 168 repeated 3-byte `utility_shake128_squeeze` pulls (504 bytes across 3 full rate blocks) match a single 504-byte squeeze byte-for-byte.
   - **FIPS 203 ML-KEM-768 KATs & Invariants:**
     - Exhaustive `Compress_d`/`Decompress_d` exactness check for all `0 <= x < 3329`.
     - NTT / InvNTT exact algebraic round-trip test.
     - Deterministic `keygen_internal` / `encaps_internal` / `decaps` NIST FIPS 203 ACVP Known Answer Test vectors (exact byte-for-byte `ek`, `dk`, `ct`, `ss` verification).
     - Implicit rejection check (1-bit ciphertext corruption yields exact `SHAKE256(z || ct')`).
     - Modulus bound rejection (`ek` coefficient `>= 3329` rejected cleanly).
   - **TLS 1.3 Wire & Handshake Self-Tests:**
     - ClientHello binary layout verifier (confirms `0x11EC` length `0x04C0`, ML-KEM-768 first, classical `0x001D` second).
     - Live TLS 1.3 handshake mode (`--connect <host> <port>`) reporting negotiated cipher suite, negotiated group (`0x11EC` hybrid vs `0x001D` classical), HRR status, and HTTP `HEAD /` response.
2. **`omnivault/test_tls13_hybrid_live.sh`**:
   - Runs the KAT binary, then (if OpenSSL 3.5+ is present locally) spawns temporary local `openssl s_server` instances testing: (a) `X25519MLKEM768` hybrid negotiation, (b) classical `X25519` fallback, and (c) forced HRR path — plus optional live check against `pq.cloudflareresearch.com` or `fedoraproject.org`.
3. **Makefile Targets:** `make test-tls13-hybrid` in both `Makefile` and `Makefile.arch-utils` (builds cleanly into `_install/bin/test_tls13_hybrid`, runs it, and cleans up).

---

## 4. Phase 2: RPM v6 Hardening in `utility_tri_pkg_rpm.c` (Deferred Follow-Up)

Once Phase 1 compiles cleanly and passes KAT + live handshake verification on your Linux/WSL host, we will proceed to Phase 2 in `utility_tri_pkg_rpm.c` (building on the `RPMSIGTAG_OPENPGP` 278 & dynamic 8-byte signature skip already in place):
1. **Dual-Signature Coexistence:** Track Tag 278 (`RPMSIGTAG_OPENPGP` array of OpenPGP v6/v4 packets) separately alongside legacy Tag 268 (`RPMSIGTAG_RSA`) in `utility_rpm_sig_info_t`.
2. **64 KB Keyring Buffer Capacity:** Ensure OpenPGP keyring/signature inspection buffers safely accommodate ~42 KB hybrid ML-DSA-87 + Ed448 public certificates.
3. **Header-Only Payload Digest Verification:** Extract and verify `RPMTAG_PAYLOADSHA256` (5092) / `RPMTAG_PAYLOADSHA256ALT` (5097) directly from the immutable main header.
4. **Strict Ascending Tag Enforcement:** Validate monotonically increasing header tag order per RPM v6 specification.

---

## 5. Risks & Mitigations

| Risk | Mitigation |
| :--- | :--- |
| Ghost `.o` members left in `libarchutils.a` when toggling `TLS_HYBRID=0` <-> `1` without `make clean` | Delete archive before recreating (`rm -f $@ && $(AR) rcs $@ ...`) across all Makefiles and track `TLS_HYBRID` mode in `.compile.stamp`. |
| Keccak finalization bug when absorbed input lands on `pos == rate - 1` | Always XOR (`^=`) both domain separator (`0x06`/`0x1F`) and final `0x80` bit into state; covered by dedicated `rate - 1` KATs. |
| Broken XOF byte stream when `SampleNTT` crosses 168-byte SHAKE-128 rate boundaries | Stateful `squeeze_pos` cursor inside `utility_keccak_ctx_t`, verified by 3-byte chunked vs one-shot 504-byte squeeze equivalence test. |
| Subtle bit-order or `i,j` transposition bug in ML-KEM-768 `SampleNTT` or NTT `zetas` | Verified deterministically by FIPS 203 ACVP Known Answer Test vectors (exact byte-for-byte `ek`, `dk`, `ct`, `ss` match). |
| `-Wpedantic -Werror` failures on 64-bit literals or C99 constructs | Strict C89 declarations at top of blocks, `/* */` comments only, and `UTILITY_U64_C(hi, lo)` macros from `utility_portable.h`. |
| Secret leakage from compiler dead-store elimination | Volatile pointer scrub loop (`tls_zeroize` / `utility_keccak_zeroize`) applied on every success and error exit path. |
