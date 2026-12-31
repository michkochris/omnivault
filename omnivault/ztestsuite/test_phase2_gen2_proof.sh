#!/usr/bin/env bash
# ==============================================================================
# Layer 0 Gen 2 Phase [2] Verification Proof Script (utility_lexer)
# Plain-text proof only (zero JSON, zero ANSI escape sequences).
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

CC="${CC:-gcc}"
CXX="${CXX:-g++}"
C89_FLAGS="-std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -I."
SAN_FLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"

TMP_BIN_SAN="/tmp/test_phase2_gen2_san_$$"
TMP_CXX_CHECK="/tmp/test_phase2_gen2_abi_$$.cc"
TMP_CXX_BIN="/tmp/test_phase2_gen2_abi_$$"

cleanup() {
    rm -f "$TMP_BIN_SAN" "$TMP_CXX_CHECK" "$TMP_CXX_BIN"
}
trap cleanup EXIT

echo "========================================================================"
echo "ARCH-UTILS GEN 2 PHASE [2] VERIFICATION PROOF (utility_lexer)"
echo "========================================================================"

echo "[1/7] Strict ANSI C89 build (TLS_HYBRID=0) + check-purity + audit-layer0"
make -f Makefile.arch-utils clean >/dev/null
make -f Makefile.arch-utils TLS_HYBRID=0 all >/dev/null
make -f Makefile.arch-utils TLS_HYBRID=0 audit-layer0 >/dev/null
echo "  STATUS: PASS"

echo "[2/7] Strict ANSI C89 symbol hygiene check (nm -u on utility_lexer.l0.o: zero stdio/errno/ctype/heap)"
FORBIDDEN_RE='^(printf|fprintf|sprintf|snprintf|vprintf|vfprintf|puts|fputs|stderr|stdout|stdin|errno|__errno_location|__ctype_b_loc|isspace|malloc|calloc|realloc|free)(@.*)?$'
if [ ! -f "utility_lexer.l0.o" ]; then
    echo "  ERROR: missing object file utility_lexer.l0.o"
    exit 1
fi
bad_syms="$(nm -u utility_lexer.l0.o | awk 'NF>=2{print $2}' | grep -E "$FORBIDDEN_RE" || true)"
if [ -n "$bad_syms" ]; then
    echo "  ERROR: forbidden symbols in utility_lexer.l0.o: $bad_syms"
    exit 1
fi
echo "  utility_lexer.l0.o undefined: $(nm -u utility_lexer.l0.o | awk 'NF>=2{print $2}' | tr '\n' ' ')"
echo "  STATUS: PASS"

echo "[3/7] Strict ANSI C89 Phase [2] test suite (O3 / NDEBUG)"
make -f Makefile.arch-utils TLS_HYBRID=0 test-gen2-phase2 | sed 's/\x1b\[[0-9;]*m//g'
echo "  STATUS: PASS"

echo "[4/7] ASan + UBSan Phase [2] adversarial test suite"
"$CC" $C89_FLAGS $SAN_FLAGS \
    "$SCRIPT_DIR/test_phase2_gen2.c" utility_lexer.c utility_slice.c utility_arena.c utility_security.c \
    -o "$TMP_BIN_SAN"
UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1" \
ASAN_OPTIONS="detect_leaks=1:halt_on_error=1" \
    "$TMP_BIN_SAN"
echo "  STATUS: PASS"

echo "[5/7] Strict ANSI C89 build (TLS_HYBRID=1)"
make -f Makefile.arch-utils clean >/dev/null
make -f Makefile.arch-utils TLS_HYBRID=1 all >/dev/null
echo "  STATUS: PASS"

echo "[6/7] C++20 FFI & ABI Layout Lock check (omnivault_guard.h: utility_token_t == 72B on LP64)"
if command -v "$CXX" >/dev/null 2>&1; then
    cat << 'EOF' > "$TMP_CXX_CHECK"
#include "omnivault_guard.h"
int main() {
    utility_lexer_t lex;
    utility_token_t tok;
    utility_diag_t diag;
    if (utility_lexer_init(&lex, utility_slice_from_cstr("ok"), nullptr, nullptr) != UTILITY_SUCCESS) return 1;
    if (utility_lexer_next(&lex, &tok, &diag) != UTILITY_SUCCESS) return 2;
    return (tok.kind == UTILITY_TOK_IDENT && tok.lexeme.len == 2U) ? 0 : 3;
}
EOF
    "$CXX" -std=c++20 -Wall -Wextra -Werror -I. "$TMP_CXX_CHECK" _install/lib/libarchutils.a -pthread -o "$TMP_CXX_BIN"
    "$TMP_CXX_BIN"
    echo "  STATUS: PASS ($CXX -std=c++20)"
else
    echo "  STATUS: SKIPPED (g++ not installed on host)"
fi

echo "[7/7] Gen 1 + Phase [1] Regression Suite (test-layer0, test-gen2-phase1, test-rpm-v6, test-layer0-security, test-tls13-hybrid)"
make -f Makefile.arch-utils TLS_HYBRID=1 test-rpm-v6 >/dev/null
make -f Makefile.arch-utils TLS_HYBRID=1 test-layer0-security >/dev/null
make -f Makefile.arch-utils TLS_HYBRID=1 test-tls13-hybrid >/dev/null
rm -f _install/lib/libarchutils.a
make -f Makefile.arch-utils TLS_HYBRID=0 test-layer0 >/dev/null
make -f Makefile.arch-utils TLS_HYBRID=0 test-gen2-phase1 >/dev/null
echo "  STATUS: PASS"

echo "========================================================================"
echo "OVERALL VERDICT: PASS"
echo "========================================================================"
