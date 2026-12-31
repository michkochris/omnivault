#!/usr/bin/env bash
# =============================================================================
# test_quasar_pike_vm.sh
# End-to-end parity & ReDoS immunity test suite for omnivault_quasar.cc
# (grep / egrep / fgrep / sed migrated to Layer 0 utility_regex.h Pike VM)
# =============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

BIN="${1:-$ROOT_DIR/_install/bin/omnivault}"
PASS=0
FAIL=0

if [ ! -x "$BIN" ]; then
    echo "[FAIL] Omnivault binary not found at: $BIN"
    exit 1
fi

check_eq() {
    local label="$1"
    local got="$2"
    local exp="$3"
    if [ "$got" = "$exp" ]; then
        echo "  [PASS] $label"
        PASS=$((PASS + 1))
    else
        echo "  [FAIL] $label (got='$got', expected='$exp')"
        FAIL=$((FAIL + 1))
    fi
}

echo "=== Omnivault Quasar Pike VM Parity Suite ($BIN) ==="

# 1. grep -w -E alternation grouping
OUT=$(printf 'foobar foo\nbarbaz\n' | "$BIN" grep -w -o -E 'foo|bar')
check_eq "grep -w -o -E 'foo|bar' on 'foobar foo'" "$OUT" "foo"

# 2. grep -x -E whole-line alternation
OUT=$(printf 'foobar\nfoo\nbar\nbaz\n' | "$BIN" grep -x -E 'foo|bar')
check_eq "grep -x -E 'foo|bar' whole-line match" "$OUT" "$(printf 'foo\nbar')"

# 3. grep -F -i fixed-string fast path
OUT=$(printf 'say HELLO world\nnope\n' | "$BIN" grep -F -i 'hello')
check_eq "grep -F -i fixed-string case-insensitive" "$OUT" "say HELLO world"

# 4. sed global zero-length match loop safety: s/a*/X/g on 'aba' -> 'XbX'
OUT=$(printf 'aba\n' | "$BIN" sed 's/a*/X/g')
check_eq "sed 's/a*/X/g' on 'aba'" "$OUT" "XbX"

# 5. sed start-anchor global replacement: s/^/pfx/g on 'foo' -> 'pfxfoo'
OUT=$(printf 'foo\n' | "$BIN" sed 's/^/pfx/g')
check_eq "sed 's/^/pfx/g' on 'foo'" "$OUT" "pfxfoo"

# 6. sed BRE replacement backreference \1
OUT=$(printf 'foo bar\n' | "$BIN" sed 's/\(foo\)/[\1]/')
check_eq "sed BRE replacement \\1" "$OUT" "[foo] bar"

# 7. sed -E multi-group replacement \2:\1
OUT=$(printf 'pkg-42\n' | "$BIN" sed -E 's/([a-z]+)-([0-9]+)/\2:\1/')
check_eq "sed -E multi-group replacement \\2:\\1" "$OUT" "42:pkg"

# 8. In-pattern BRE backreference fail-closed rejection (exit 2)
set +e
printf 'aa\n' | "$BIN" grep '\(a\)\1' >/dev/null 2>&1
RC=$?
set -e
check_eq "grep BRE backreference \\(a\\)\\1 fails closed (exit 2)" "$RC" "2"

# 9. ReDoS immunity: pathological (a+)+$ against 40 a's + '!'
REDOS_IN="$(printf '%0.sa' {1..40})!"
T0=$(date +%s)
set +e
printf '%s\n' "$REDOS_IN" | "$BIN" grep -E '(a+)+$' >/dev/null 2>&1
RC=$?
set -e
T1=$(date +%s)
ELAPSED=$((T1 - T0))
if [ "$RC" -eq 1 ] && [ "$ELAPSED" -le 2 ]; then
    echo "  [PASS] ReDoS immunity '(a+)+$' linear-time completion (${ELAPSED}s, exit 1)"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] ReDoS immunity '(a+)+$' (rc=$RC, elapsed=${ELAPSED}s)"
    FAIL=$((FAIL + 1))
fi

# 10. NUL-byte line preservation (pattern after embedded NUL must still match)
set +e
printf 'abc\000needle\n' | "$BIN" grep -q 'needle'
RC=$?
set -e
check_eq "grep NUL-safe slice matches past embedded NUL byte" "$RC" "0"

echo "RESULT: $PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
