#!/usr/bin/env bash
# =============================================================================
# test_text_realignment_proof.sh
# End-to-end local Linux verification & deterministic proof archival script for
# the Omnivault / arch-utils pre-Gen-2 text, comparator, config, and grep/sed
# realignment. Writes plain-text text_realignment_proof.txt.
# =============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

PROOF_FILE="$SCRIPT_DIR/text_realignment_proof.txt"
CC="${CC:-cc}"
CXX="${CXX:-c++}"

{
    echo "============================================================================="
    echo "OMNIVAULT / ARCH-UTILS TEXT & COMPARATOR REALIGNMENT VERIFICATION PROOF"
    echo "============================================================================="
    echo "Toolchain: CC=${CC} CXX=${CXX}"
    echo ""

    echo "[1/6] TLS 1.3 Untouched Guard Verification"
    if command -v git >/dev/null 2>&1 && git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        TLS_DIFF=$(git diff -- utility_tls13.c utility_tls13.h utility_tls13_hybrid.c utility_tls13_hybrid.h || true)
        if [ -n "$TLS_DIFF" ]; then
            echo "  [FAIL] TLS 1.3 files were modified!"
            exit 1
        fi
        echo "  [PASS] utility_tls13*.{c,h} completely untouched"
    else
        echo "  [SKIP] git metadata not present in standalone directory"
    fi
    echo ""

    echo "[2/6] Building Layer 0 libarchutils.a (Strict ANSI C89 -Werror -Wshadow -Wundef)"
    make libarchutils.a
    echo "  [PASS] libarchutils.a compiled cleanly"
    echo ""

    echo "[3/6] Symbol Hygiene Audit (Zero __ctype_b_loc / regcomp / strcasecmp in realigned objects)"
    make binary
    for obj in utility_tri_pkg.l0.o utility_tri_pkg_deb.l0.o utility_tri_pkg_rpm.l0.o utility_tri_pkg_alpm.l0.o utility_config.l0.o omnivault_http_fsm.o omnivault_quasar.o omnivault_ion.o; do
        if [ ! -f "$obj" ]; then
            echo "  [FAIL] Missing object file: $obj"
            exit 1
        fi
        BAD_SYMS=$(nm -u "$obj" | grep -E '(__ctype_b_loc|__ctype_tolower_loc|__ctype_toupper_loc|regcomp|regexec|regfree|strcasecmp|strcasestr)' || true)
        if [ -n "$BAD_SYMS" ]; then
            echo "  [FAIL] Forbidden legacy symbols in $obj:"
            echo "$BAD_SYMS"
            exit 1
        fi
        echo "  [PASS] $obj symbol hygiene clean"
    done
    echo ""

    echo "[4/6] Running test_text_realignment.c (Strict C89 + ASan + UBSan)"
    "$CC" -std=c89 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef \
        -g -O1 -fsanitize=address,undefined -I. \
        "$SCRIPT_DIR/test_text_realignment.c" \
        utility_tri_pkg.c utility_tri_pkg_deb.c utility_tri_pkg_rpm.c utility_tri_pkg_alpm.c \
        utility_config.c utility_state.c utility_stream.c utility_http_fsm.c utility_network.c \
        utility_http_2.c utility_http_3.c utility_cpio.c utility_security.c utility_slice.c \
        utility_arena.c utility_lexer.c utility_expression.c utility_regex.c utility_diff.c \
        utility_keccak.c utility_mlkem768.c utility_tls13.c utility_digestion.c \
        utility_defensive.c utility_host.c utility_antimatter.c \
        utility_deflate.c utility_xz.c utility_zstd.c \
        utility_truematter.c utility_rawmatter.c utility_neomatter.c utility_voidmatter.c \
        utility_mirrormatter.c utility_spinmatter.c utility_darkmatter.c utility_fluxmatter.c \
        utility_oddmatter.c utility_submatter.c utility_exomatter.c utility_nullmatter.c \
        -pthread -o _install/bin/test_text_realignment
    ./_install/bin/test_text_realignment
    echo ""

    echo "[5/6] Running test_omni_ffi_guard.cc (C++20 -fno-exceptions -fno-rtti + ASan + UBSan)"
    "$CXX" -std=c++20 -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
        -g -O1 -fsanitize=address,undefined -I. \
        "$SCRIPT_DIR/test_omni_ffi_guard.cc" omnivault_guard.cc \
        _install/lib/libarchutils.a -pthread -o _install/bin/test_omni_ffi_guard
    ./_install/bin/test_omni_ffi_guard
    echo ""

    echo "[6/6] Running omnivault_quasar.cc Pike VM Parity & ReDoS Suite + Gen 2 Phase 4a Regression"
    bash "$SCRIPT_DIR/test_quasar_pike_vm.sh" ./_install/bin/omnivault
    make test-gen2-phase4a
    echo ""
    echo "============================================================================="
    echo "ALL TEXT & COMPARATOR REALIGNMENT CHECKS PASSED"
    echo "============================================================================="
} 2>&1 | tee "$PROOF_FILE"
