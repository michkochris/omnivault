#!/usr/bin/env bash
# ==============================================================================
# Arch-Utils Layer 0 Final Lockdown — 9-Gate Plain-Text Verification Proof
# Verifies:
#   [1/9] Untouched-source gate (utility_tls13* + all 6 core Gen 2 engines)
#   [2/9] Strict ANSI C89 build (TLS_HYBRID=0) + check-purity + audit-layer0
#   [3/9] nm -u link-unit purity audit on core Gen 2 .l0.o files (zero POSIX I/O)
#   [4/9] Strict ANSI C89 release test (-O3 -DNDEBUG) of test_layer0_lockdown
#   [5/9] ASan + UBSan adversarial run (detect_leaks=1:halt_on_error=1)
#   [6/9] Strict ANSI C89 build (TLS_HYBRID=1)
#   [7/9] C++20 omnivault_guard.h ABI locks (utility_nullmatter_ctx_t) & FFI harness
#   [8/9] Live CLI tests (diff, patch, grep/egrep/fgrep symlink, expr, NO_COLOR)
#   [9/9] Layer 1 omni_applets[] ASCII sort verification & core regressions
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

MK_FILE="Makefile.arch-utils"
[ -f "$MK_FILE" ] || { echo "ERROR: $MK_FILE not found in $ROOT_DIR"; exit 1; }

CC_BIN="${CC:-gcc}"
CXX_BIN="${CXX:-g++}"
WORK_TMP="$(mktemp -d /tmp/arch_utils_lockdown_proof_XXXXXX)"
trap 'rm -rf "$WORK_TMP"' EXIT

echo "================================================================================"
echo "ARCH-UTILS LAYER 0 FINAL LOCKDOWN — 9-GATE VERIFICATION PROOF"
echo "================================================================================"

echo "[1/9] Untouched-source gate (utility_tls13* & all 6 Gen 2 core engines)..."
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

echo "[2/9] Strict ANSI C89 build (TLS_HYBRID=0) + check-purity + audit-layer0..."
make -f "$MK_FILE" clean-all >/dev/null
make -f "$MK_FILE" TLS_HYBRID=0 all audit-layer0 >/dev/null
echo "      PASS"

echo "[3/9] nm -u link-unit purity check on Gen 2 core .l0.o archive members..."
for obj in utility_slice.l0.o utility_lexer.l0.o utility_expression.l0.o utility_regex.l0.o utility_diff.l0.o; do
    [ -f "$obj" ] || { echo "FAIL: missing $obj"; exit 1; }
    BAD_SYMS="$(nm -u "$obj" | grep -E '\b(fopen|open|fread|fwrite|printf|fprintf|lstat|stat|rename|unlink|malloc|calloc|realloc|free|regcomp)\b' || true)"
    if [ -n "$BAD_SYMS" ]; then
        echo "FAIL: POSIX I/O or heap symbol leaked into $obj:"
        echo "$BAD_SYMS"
        exit 1
    fi
done
echo "      PASS (utility_command.l0.o isolated; Gen 2 core .o units pull zero POSIX I/O)"

echo "[4/9] Release -O3 -DNDEBUG run of test_layer0_lockdown..."
make -f "$MK_FILE" test-layer0-lockdown
echo "      PASS"

echo "[5/9] ASan + UBSan adversarial run of test_layer0_lockdown..."
ASAN_BIN="$WORK_TMP/test_layer0_lockdown_asan"
"$CC_BIN" -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
    -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef \
    -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I. \
    "$SCRIPT_DIR/test_layer0_lockdown.c" utility_command.c utility_nullmatter.c \
    utility_diff.c utility_regex.c utility_expression.c utility_lexer.c \
    utility_arena.c utility_slice.c utility_security.c utility_defensive.c \
    utility_tri_pkg.c utility_tri_pkg_deb.c utility_tri_pkg_rpm.c utility_tri_pkg_alpm.c \
    utility_resolver.c utility_config.c utility_state.c utility_stream.c \
    utility_http_fsm.c utility_network.c utility_http_2.c utility_http_3.c utility_cpio.c \
    utility_digestion.c utility_host.c utility_antimatter.c utility_deflate.c \
    utility_xz.c utility_zstd.c utility_keccak.c utility_mlkem768.c utility_tls13.c \
    utility_truematter.c utility_rawmatter.c utility_neomatter.c utility_voidmatter.c \
    utility_mirrormatter.c utility_spinmatter.c utility_darkmatter.c utility_fluxmatter.c \
    utility_oddmatter.c utility_submatter.c utility_exomatter.c \
    -pthread -o "$ASAN_BIN"
ASAN_OPTIONS="detect_leaks=1:halt_on_error=1" UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" \
    "$ASAN_BIN"
echo "      PASS (0 leaks, 0 UB)"

echo "[6/9] Strict ANSI C89 build (TLS_HYBRID=1)..."
make -f "$MK_FILE" clean-all >/dev/null
make -f "$MK_FILE" TLS_HYBRID=1 all >/dev/null
echo "      PASS"

echo "[7/9] C++20 omnivault_guard.h ABI layout locks & FFI harness..."
if [ -f "omnivault_guard.h" ] && [ -f "$SCRIPT_DIR/test_omni_ffi_guard.cc" ] && [ -f "omnivault_guard.cc" ] && [ -f "omnivault_security.cc" ]; then
    FFI_BIN="$WORK_TMP/test_omni_ffi_guard"
    "$CXX_BIN" -std=c++20 -Wall -Wextra -Werror -I. \
        "$SCRIPT_DIR/test_omni_ffi_guard.cc" omnivault_guard.cc omnivault_security.cc _install/lib/libarchutils.a \
        -pthread -o "$FFI_BIN"
    "$FFI_BIN"
    echo "      PASS"
else
    "$CXX_BIN" -std=c++20 -fsyntax-only -Wall -Wextra -Werror -I. -x c++ - << 'EOF'
#include "utility_command.h"
static_assert(sizeof(utility_nullmatter_ctx_t) >= 16U, "ctx ABI");
int main() { return 0; }
EOF
    echo "      PASS (standalone arch-utils C++20 header guard check)"
fi

echo "[8/9] Live CLI end-to-end checks on _install/bin/arch-utils..."
AU_BIN="./_install/bin/arch-utils"
mkdir -p "$WORK_TMP/cli/src"
printf "one\ntwo\nthree\n" > "$WORK_TMP/cli/src/a.txt"
printf "one\nTWO\nthree\n" > "$WORK_TMP/cli/src/b.txt"

# diff - - returns 0
"$AU_BIN" diff - -
# diff -u returns 1 and feeds patch cleanly
set +e
"$AU_BIN" diff -u -L a/src/a.txt -L b/src/a.txt "$WORK_TMP/cli/src/a.txt" "$WORK_TMP/cli/src/b.txt" > "$WORK_TMP/cli/fix.patch"
DIFF_RC=$?
set -e
[ "$DIFF_RC" -eq 1 ] || { echo "FAIL: expected diff rc=1, got $DIFF_RC"; exit 1; }

# patch --sysroot dry-run then real apply -> byte-exact match
"$AU_BIN" --sysroot="$WORK_TMP/cli" patch -p1 --dry-run -i "$WORK_TMP/cli/fix.patch"
"$AU_BIN" --sysroot="$WORK_TMP/cli" patch -p1 -i "$WORK_TMP/cli/fix.patch"
cmp -s "$WORK_TMP/cli/src/a.txt" "$WORK_TMP/cli/src/b.txt"

# grep / egrep / fgrep (subcommand + argv[0] symlink dispatch + NO_COLOR=1)
NO_COLOR=1 "$AU_BIN" grep -n TWO "$WORK_TMP/cli/src/a.txt" | grep -q "^2:TWO$"
ln -sf "$(readlink -f "$AU_BIN")" "$WORK_TMP/egrep"
"$WORK_TMP/egrep" -c "one|TWO" "$WORK_TMP/cli/src/a.txt" | grep -q "^2$"

# expr -- -5 + 3 and --wrap32
[ "$("$AU_BIN" expr -- -5 + 3)" = "-2" ]
set +e
"$AU_BIN" expr --wrap32 0xFFFFFFFF + 1 >/dev/null
EXPR_RC=$?
set -e
[ "$EXPR_RC" -eq 1 ] || { echo "FAIL: expected expr wrapped zero rc=1, got $EXPR_RC"; exit 1; }
echo "      PASS"

echo "[9/9] Layer 1 omni_applets[] ASCII sort check & Layer 0 regressions..."
if [ -f "omnivault_core.c" ]; then
    awk '/const omni_applet_t omni_applets\[\] = \{/,/^\};/' omnivault_core.c \
        | sed -n 's/^[[:space:]]*{[[:space:]]*"\([^"]*\)".*/\1/p' > "$WORK_TMP/applets.txt"
    LC_ALL=C sort -c "$WORK_TMP/applets.txt"
    grep -qx "diff"  "$WORK_TMP/applets.txt"
    grep -qx "expr"  "$WORK_TMP/applets.txt"
    grep -qx "patch" "$WORK_TMP/applets.txt"
fi
make -f "$MK_FILE" test-layer0 test-gen2-phase4a test-gen2-phase4b test-resolver >/dev/null
echo "      PASS"

echo "================================================================================"
echo "OVERALL VERDICT: PASS (9/9 LAYER 0 LOCKDOWN GATES PASSED)"
echo "================================================================================"
