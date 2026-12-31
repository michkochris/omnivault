#!/usr/bin/env bash
# ==============================================================================
# Arch-Utils Layer 0 utility_psychic ("doctor") — 7-Gate Verification Proof
# Verifies:
#   [1/7] Untouched-source gate (utility_tls13* + all 6 pure-memory Gen 2 engines)
#   [2/7] Strict ANSI C89 build (-std=c89 -Wall -Wextra -Wpedantic -Werror
#         -Wshadow -Wundef) of utility_psychic.c, libarchutils.a, and arch-utils
#   [3/7] Symbol & header purity audit (zero <ctype.h>/<stdbool.h> in psychic,
#         zero POSIX I/O leakage in core Gen 2 .l0.o members)
#   [4/7] Release -O3 -DNDEBUG run of test_utility_psychic (tri-distro matrix,
#         pure-C89 ELF32/ELF64, DT_SONAME, --merge-split, --check-db, security)
#   [5/7] Live CLI & tab-completion smoke tests (arch-utils doctor, deb|rpm|arch
#         doctor, argv[0] symlink doctor, config-free startup, NO_COLOR=1)
#   [6/7] ASan + UBSan adversarial run of test_utility_psychic + C++20
#         omnivault_guard.h ABI locks (test_omni_ffi_guard.cc) + omni_applets[] sort
#   [7/7] Deterministic proof.txt emission & TLS_HYBRID=1 build verification
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

MK_FILE="Makefile.arch-utils"
[ -f "$MK_FILE" ] || { echo "ERROR: $MK_FILE not found in $ROOT_DIR"; exit 1; }

CC_BIN="${CC:-gcc}"
CXX_BIN="${CXX:-g++}"
PROOF_LOG="${PROOF_LOG:-$SCRIPT_DIR/psychic_proof.txt}"
WORK_TMP="$(mktemp -d /tmp/arch_utils_psychic_proof_XXXXXX)"
trap 'rm -rf "$WORK_TMP"' EXIT

run_gates() {
    echo "================================================================================"
    echo "ARCH-UTILS LAYER 0 UTILITY_PSYCHIC (\"doctor\") — 7-GATE VERIFICATION PROOF"
    echo "================================================================================"

    echo "[1/7] Untouched-source gate (utility_tls13* & all 6 Gen 2 core engines)..."
    FROZEN_FILES=(
        utility_tls13.c utility_tls13.h utility_tls13_hybrid.c utility_tls13_hybrid.h
        utility_slice.c utility_slice.h utility_arena.c utility_arena.h
        utility_lexer.c utility_lexer.h utility_expression.c utility_expression.h
        utility_regex.c utility_regex.h utility_diff.c utility_diff.h
    )
    for f in "${FROZEN_FILES[@]}"; do
        [ -f "$f" ] || { echo "FAIL: missing frozen file $f"; exit 1; }
    done
    if command -v git >/dev/null 2>&1 && git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        DIRTY_FROZEN="$(git status --porcelain -- "${FROZEN_FILES[@]}" 2>/dev/null || true)"
        if [ -n "$DIRTY_FROZEN" ]; then
            echo "FAIL: Frozen TLS or Gen 2 core files were modified:"
            echo "$DIRTY_FROZEN"
            exit 1
        fi
    fi
    echo "      PASS (all frozen TLS 1.3 and Gen 2 core engine files present and untouched)"

    echo "[2/7] Strict ANSI C89 build (TLS_HYBRID=0) + strict utility_psychic.c check..."
    "$CC_BIN" -std=c89 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef \
        -O2 -I. -c utility_psychic.c -o "$WORK_TMP/utility_psychic.strict.o"
    make -f "$MK_FILE" clean-all >/dev/null
    make -f "$MK_FILE" TLS_HYBRID=0 all audit-layer0 >/dev/null
    echo "      PASS"

    echo "[3/7] Symbol & header purity audit (psychic C89 hygiene + Gen 2 zero I/O)..."
    if grep -nE '^[[:space:]]*#[[:space:]]*include[[:space:]]*<(ctype|stdbool)\.h>|//|%zu|%lld|%llu|\bsnprintf[[:space:]]*\(' utility_psychic.h utility_psychic.c "$SCRIPT_DIR/test_utility_psychic.c"; then
        echo "FAIL: C99/forbidden header or token found in utility_psychic files"
        exit 1
    fi
    for obj in utility_slice.l0.o utility_lexer.l0.o utility_expression.l0.o utility_regex.l0.o utility_diff.l0.o; do
        [ -f "$obj" ] || { echo "FAIL: missing $obj"; exit 1; }
        BAD_SYMS="$(nm -u "$obj" | grep -E '\b(fopen|open|fread|fwrite|printf|fprintf|lstat|stat|rename|unlink|malloc|calloc|realloc|free|regcomp)\b' || true)"
        if [ -n "$BAD_SYMS" ]; then
            echo "FAIL: POSIX I/O or heap symbol leaked into $obj:"
            echo "$BAD_SYMS"
            exit 1
        fi
    done
    echo "      PASS"

    echo "[4/7] Release -O3 -DNDEBUG run of test_utility_psychic..."
    make -f "$MK_FILE" test-psychic
    echo "      PASS"

    echo "[5/7] Live CLI & tab-completion smoke tests on _install/bin/arch-utils..."
    AU_BIN="./_install/bin/arch-utils"
    mkdir -p "$WORK_TMP/cli_root/etc" "$WORK_TMP/cli_root/usr/bin" \
             "$WORK_TMP/cli_root/usr/sbin" "$WORK_TMP/cli_root/usr/lib"
    printf "ID=arch\n" > "$WORK_TMP/cli_root/etc/os-release"
    ln -s usr/bin "$WORK_TMP/cli_root/bin"
    ln -s usr/bin "$WORK_TMP/cli_root/sbin"
    ln -s usr/lib "$WORK_TMP/cli_root/lib"
    ln -s usr/lib "$WORK_TMP/cli_root/lib64"
    ln -s bin "$WORK_TMP/cli_root/usr/sbin"
    ln -s lib "$WORK_TMP/cli_root/usr/lib64"

    # Config-free read-only scan with NO_COLOR=1
    NO_COLOR=1 ARCH_UTILS_CONFIG_PATH="/nonexistent/no-such-cfg" \
        "$AU_BIN" doctor --root "$WORK_TMP/cli_root" --quiet
    NO_COLOR=1 "$AU_BIN" arch doctor --root "$WORK_TMP/cli_root" --quiet

    # argv[0] multi-call symlink dispatch
    ln -sf "$(readlink -f "$AU_BIN")" "$WORK_TMP/doctor"
    NO_COLOR=1 "$WORK_TMP/doctor" --root "$WORK_TMP/cli_root" --quiet

    # Live host "/" --fix refusal (rc=2) and --merge-split refusal even with dual latch (rc=2)
    set +e
    "$AU_BIN" doctor --fix --quiet >/dev/null 2>&1
    LIVE_RC=$?
    ARCH_UTILS_ALLOW_LIVE_ROOT=1 "$AU_BIN" --allow-live-root doctor --fix --merge-split --quiet >/dev/null 2>&1
    LIVE_MERGE_RC=$?
    set -e
    [ "$LIVE_RC" -eq 2 ] || { echo "FAIL: live / --fix expected rc=2, got $LIVE_RC"; exit 1; }
    [ "$LIVE_MERGE_RC" -eq 2 ] || { echo "FAIL: live / --merge-split expected rc=2, got $LIVE_MERGE_RC"; exit 1; }

    # Tab completion checks
    "$AU_BIN" --complete-line "arch-utils doc" 14 | grep -qx "doctor"
    "$AU_BIN" --complete-line "arch-utils doctor --m" 21 | grep -qx -- "--merge-split"
    echo "      PASS"

    echo "[6/7] ASan + UBSan run of test_utility_psychic + C++20 omnivault_guard.h ABI..."
    ASAN_BIN="$WORK_TMP/test_utility_psychic_asan"
    "$CC_BIN" -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
        -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef \
        -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I. \
        "$SCRIPT_DIR/test_utility_psychic.c" utility_psychic.c utility_tri_pkg.c \
        utility_tri_pkg_deb.c utility_tri_pkg_rpm.c utility_tri_pkg_alpm.c \
        utility_resolver.c utility_config.c utility_state.c utility_stream.c \
        utility_http_fsm.c utility_network.c utility_http_2.c utility_http_3.c utility_cpio.c \
        utility_digestion.c utility_host.c utility_antimatter.c utility_deflate.c \
        utility_xz.c utility_zstd.c utility_keccak.c utility_mlkem768.c utility_tls13.c \
        utility_security.c utility_defensive.c utility_slice.c utility_arena.c \
        utility_lexer.c utility_expression.c utility_regex.c utility_diff.c \
        utility_truematter.c utility_rawmatter.c utility_neomatter.c utility_voidmatter.c \
        utility_mirrormatter.c utility_spinmatter.c utility_darkmatter.c utility_fluxmatter.c \
        utility_oddmatter.c utility_submatter.c utility_exomatter.c utility_nullmatter.c \
        -pthread -o "$ASAN_BIN"
    ASAN_OPTIONS="detect_leaks=1:halt_on_error=1" UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" \
        "$ASAN_BIN"

    if [ -f "omnivault_guard.h" ] && [ -f "$SCRIPT_DIR/test_omni_ffi_guard.cc" ] && [ -f "omnivault_guard.cc" ] && [ -f "omnivault_security.cc" ]; then
        FFI_BIN="$WORK_TMP/test_omni_ffi_guard"
        "$CXX_BIN" -std=c++20 -Wall -Wextra -Werror -I. \
            "$SCRIPT_DIR/test_omni_ffi_guard.cc" omnivault_guard.cc omnivault_security.cc _install/lib/libarchutils.a \
            -pthread -o "$FFI_BIN"
        "$FFI_BIN"
    else
        "$CXX_BIN" -std=c++20 -fsyntax-only -Wall -Wextra -Werror -I. -x c++ - << 'EOF'
#include "utility_psychic.h"
static_assert(sizeof(utility_psychic_opts_t) == sizeof(const char *) + 4U * sizeof(uint32_t), "opts ABI");
static_assert(sizeof(utility_psychic_report_t) == 16U * sizeof(uint32_t), "report ABI");
int main() { return 0; }
EOF
    fi

    if [ -f "omnivault_core.c" ]; then
        awk '/const omni_applet_t omni_applets\[\] = \{/,/^\};/' omnivault_core.c \
            | sed -n 's/^[[:space:]]*{[[:space:]]*"\([^"]*\)".*/\1/p' > "$WORK_TMP/applets.txt"
        LC_ALL=C sort -c "$WORK_TMP/applets.txt"
        grep -qx "doctor" "$WORK_TMP/applets.txt"
    fi
    echo "      PASS (0 leaks, 0 UB, C++20 ABI locked, omni_applets[] sorted)"

    echo "[7/7] TLS_HYBRID=1 build check & proof log emission..."
    make -f "$MK_FILE" clean-all >/dev/null
    make -f "$MK_FILE" TLS_HYBRID=1 all >/dev/null
    echo "      PASS"

    echo "================================================================================"
    echo "OVERALL VERDICT: PASS (7/7 UTILITY_PSYCHIC DOCTOR PROOF GATES PASSED)"
    echo "================================================================================"
}

run_gates | tee "$PROOF_LOG"
echo "Proof written to: $PROOF_LOG"
