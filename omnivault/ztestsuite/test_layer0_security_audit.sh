#!/usr/bin/env bash
# ==============================================================================
# test_layer0_security_audit.sh
# Unified 11-Check Plain-Text Layer 0 Security Audit Harness:
#   PASS 1: Strict C89 build (0 warnings) + ASan & UBSan sweep
#   PASS 2: Adversarial corpus (SEC-01..SEC-06), C++20 FFI guard (SEC-07),
#           and nm -u symbol hygiene on libarchutils.a (SEC-08)
# Output: Pure plain text (zero JSON, zero ANSI escape codes).
# ==============================================================================
set -u

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

WORK_DIR="/tmp/layer0_sec_audit_$$"
REPORT_FILE="$SCRIPT_DIR/layer0_security_audit_results.txt"
mkdir -p "$WORK_DIR"

cleanup() {
    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

PASS_COUNT=0
TOTAL_CHECKS=11
REPORT_LINES=""

emit() {
    echo "$1"
    REPORT_LINES="${REPORT_LINES}${1}"$'\n'
}

record_pass() {
    PASS_COUNT=$((PASS_COUNT + 1))
}

# 1. [BUILD] arch-utils + Layer 0 Security (C89 strict, 0 warnings)
BUILD_LOG="$WORK_DIR/build.log"
if make -f Makefile.arch-utils clean >/dev/null 2>&1 && \
   make -f Makefile.arch-utils TLS_HYBRID=1 static binary >"$BUILD_LOG" 2>&1 && \
   gcc -std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O2 \
       -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -I. \
       "$SCRIPT_DIR/test_layer0_security.c" _install/lib/libarchutils.a -o "$WORK_DIR/test_layer0_security" >>"$BUILD_LOG" 2>&1 && \
   g++ -std=c++20 -Wall -Wextra -Werror -O2 -I. \
       "$SCRIPT_DIR/test_omni_ffi_guard.cc" omnivault_guard.cc omnivault_security.cc _install/lib/libarchutils.a \
       -o "$WORK_DIR/test_omni_ffi_guard" >>"$BUILD_LOG" 2>&1; then
    WARN_CNT=$(grep -ci 'warning:' "$BUILD_LOG" || true)
    if [ "$WARN_CNT" -eq 0 ]; then
        emit "[BUILD]   arch-utils + Layer 0 Security (C89 strict) : PASS (0 warnings)"
        record_pass
    else
        emit "[BUILD]   arch-utils + Layer 0 Security (C89 strict) : FAIL (${WARN_CNT} warnings)"
    fi
else
    emit "[BUILD]   arch-utils + Layer 0 Security (C89 strict) : FAIL"
    tail -n 30 "$BUILD_LOG"
    printf "%s" "$REPORT_LINES" > "$REPORT_FILE"
    exit 1
fi

# 2-3. [ASAN] & [UBSAN] Pass 1 Sanitizer Sweep on test-layer0, test-tls13-hybrid, test-rpm-v6, test-layer0-security
SAN_FLAGS="-std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -I."
SAN_LOG="$WORK_DIR/san.log"
ASAN_OK=1
UBSAN_OK=1

SAN_SRCS=$(ls utility_*.c | grep -vE '^(utility_tls13|utility_md5sums)\.c$')
SAN_OBJ_DIR="$WORK_DIR/san_objs"
mkdir -p "$SAN_OBJ_DIR"
SAN_BUILD_OK=1
: > "$SAN_LOG"
for src in $SAN_SRCS; do
    if ! gcc $SAN_FLAGS -c "$src" -o "$SAN_OBJ_DIR/${src%.c}.o" >>"$SAN_LOG" 2>&1; then
        SAN_BUILD_OK=0
        break
    fi
done
if [ "$SAN_BUILD_OK" -eq 1 ] && \
   ar rcs "$WORK_DIR/libarchutils_san.a" "$SAN_OBJ_DIR"/*.o >>"$SAN_LOG" 2>&1 && \
   gcc $SAN_FLAGS "$SCRIPT_DIR/test_tls13_hybrid.c" "$WORK_DIR/libarchutils_san.a" -pthread -o "$WORK_DIR/san_tls" >>"$SAN_LOG" 2>&1 && \
   gcc $SAN_FLAGS "$SCRIPT_DIR/test_rpm_v6.c" "$WORK_DIR/libarchutils_san.a" -pthread -o "$WORK_DIR/san_rpm" >>"$SAN_LOG" 2>&1 && \
   gcc $SAN_FLAGS "$SCRIPT_DIR/test_layer0_security.c" "$WORK_DIR/libarchutils_san.a" -pthread -o "$WORK_DIR/san_sec" >>"$SAN_LOG" 2>&1 && \
   gcc $SAN_FLAGS "$SCRIPT_DIR/test_layer0.c" "$WORK_DIR/libarchutils_san.a" -pthread -o "$WORK_DIR/san_layer0" >>"$SAN_LOG" 2>&1; then
    export ASAN_OPTIONS="detect_leaks=0:halt_on_error=1"
    export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
    for bin in "$WORK_DIR/san_tls" "$WORK_DIR/san_rpm" "$WORK_DIR/san_sec" "$WORK_DIR/san_layer0"; do
        if ! "$bin" >>"$SAN_LOG" 2>&1; then
            if grep -q "AddressSanitizer" "$SAN_LOG"; then ASAN_OK=0; fi
            if grep -q "runtime error:" "$SAN_LOG"; then UBSAN_OK=0; fi
            if [ "$ASAN_OK" -eq 1 ] && [ "$UBSAN_OK" -eq 1 ]; then
                ASAN_OK=0
                UBSAN_OK=0
            fi
        fi
    done
else
    ASAN_OK=0
    UBSAN_OK=0
fi

if [ "$ASAN_OK" -eq 1 ]; then
    emit "[ASAN]    test-layer0 / test-tls13-hybrid / rpm-v6   : PASS (0 errors)"
    record_pass
else
    emit "[ASAN]    test-layer0 / test-tls13-hybrid / rpm-v6   : FAIL"
    tail -n 25 "$SAN_LOG"
fi

if [ "$UBSAN_OK" -eq 1 ]; then
    emit "[UBSAN]   test-layer0 / test-tls13-hybrid / rpm-v6   : PASS (0 errors)"
    record_pass
else
    emit "[UBSAN]   test-layer0 / test-tls13-hybrid / rpm-v6   : FAIL"
    tail -n 25 "$SAN_LOG"
fi

# 4-9. [SEC-01..SEC-06] Adversarial Corpus
SEC_OUT=$("$WORK_DIR/test_layer0_security" 2>&1)
while IFS= read -r line; do
    [ -z "$line" ] && continue
    emit "$line"
    if echo "$line" | grep -q ": PASS"; then
        record_pass
    fi
done <<EOF
$SEC_OUT
EOF

# 10. [SEC-07] C89 <-> C++20 FFI static_assert & noexcept
FFI_OUT=$("$WORK_DIR/test_omni_ffi_guard" 2>&1)
emit "$FFI_OUT"
if echo "$FFI_OUT" | grep -q ": PASS"; then
    record_pass
fi

# 11. [SEC-08] nm -u symbol hygiene on libarchutils.a (zero external crypto/compression/C++ libs)
NM_BAD=$(nm -u _install/lib/libarchutils.a 2>/dev/null | grep -E ' (SSL_|EVP_|CRYPTO_|ZSTD_|lzma_|inflateInit|deflateInit|curl_|_Z|__cxa_)' || true)
if [ -z "$NM_BAD" ]; then
    emit "[SEC-08]  nm -u symbol hygiene (libarchutils.a)      : PASS"
    record_pass
else
    emit "[SEC-08]  nm -u symbol hygiene (libarchutils.a)      : FAIL"
    echo "$NM_BAD" | head -n 10
fi

emit "================================================================================"
if [ "$PASS_COUNT" -eq "$TOTAL_CHECKS" ]; then
    emit "VERDICT: ALL LAYER 0 SECURITY CHECKS PASSED (${PASS_COUNT}/${TOTAL_CHECKS})"
    emit "================================================================================"
    printf "%s" "$REPORT_LINES" > "$REPORT_FILE"
    exit 0
else
    emit "VERDICT: ${PASS_COUNT}/${TOTAL_CHECKS} LAYER 0 SECURITY CHECKS PASSED"
    emit "================================================================================"
    printf "%s" "$REPORT_LINES" > "$REPORT_FILE"
    exit 1
fi
