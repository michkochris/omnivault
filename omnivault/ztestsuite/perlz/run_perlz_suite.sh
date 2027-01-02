#!/bin/sh
set -eu

# Strict POSIX sh 4-gate runner for ztestsuite/perlz/ (zero bashisms, zero JSON)
ROOT_DIR=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
SUITE_DIR="$ROOT_DIR/ztestsuite/perlz"
FIX_DIR="$SUITE_DIR/fixtures"
PROOF_FILE="$SUITE_DIR/perlz_proof.txt"

ADEREGT_BIN="${ADEREGT_BIN:-$ROOT_DIR/_install/bin/a-de-regt}"
PERLZ_BIN="${PERLZ_BIN:-$ROOT_DIR/_install/bin/perlz}"
ARCH_UTILS_BIN="${ARCH_UTILS_BIN:-$ROOT_DIR/_install/bin/arch-utils}"
SKIP_EMBED="${SKIP_EMBED:-0}"

TMP_DIR="/tmp/perlz_suite_run_$$"
mkdir -p "$TMP_DIR"
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM

for bin in "$ADEREGT_BIN" "$PERLZ_BIN" "$ARCH_UTILS_BIN"; do
    if [ ! -x "$bin" ]; then
        printf "ERROR: required binary missing or not executable: %s\n" "$bin" >&2
        exit 1
    fi
done

{
    printf "PERLZ EXTENSIVE SUITE PROOF\n"
    printf "===========================\n"
} > "$PROOF_FILE"

total_suites=0
passed_suites=0
failed_suites=0

for f in "$SUITE_DIR"/extensive_perl_test_*.pl; do
    [ -f "$f" ] || continue
    total_suites=$((total_suites + 1))
    base=$(basename "$f" .pl)
    g1="FAIL"
    g2="FAIL"
    g3="FAIL"
    g4="FAIL"
    run_stat="0/0"
    overall="FAIL"

    # Suites 09 and 12 load MockMod and lib/perlz/*.pm via explicit -I under --no-env
    inc_flags=""
    case "$base" in
        extensive_perl_test_09|extensive_perl_test_12)
            inc_flags="-I$ROOT_DIR/lib/perlz -I$FIX_DIR"
            ;;
    esac

    # Gate 1: a-de-regt scan -Werror --no-color
    if "$ADEREGT_BIN" scan -Werror --no-color "$f" >"$TMP_DIR/g1.out" 2>"$TMP_DIR/g1.err"; then
        g1="OK"
    fi

    # Gate 2: perlz --no-env --parse-only
    if "$PERLZ_BIN" --no-env $inc_flags --parse-only "$f" >"$TMP_DIR/g2.out" 2>"$TMP_DIR/g2.err"; then
        g2="OK"
    fi

    # Gate 3: perlz --no-env execution + RESULT: PASS N/N FAIL 0
    if "$PERLZ_BIN" --no-env $inc_flags "$f" >"$TMP_DIR/g3.out" 2>"$TMP_DIR/g3.err"; then
        last_line=$(tail -n 1 "$TMP_DIR/g3.out" || true)
        case "$last_line" in
            "RESULT: PASS "*" FAIL 0")
                run_stat=$(printf "%s\n" "$last_line" | awk '{print $3}')
                g3="OK"
                ;;
        esac
    fi

    # Gate 4: arch-utils perlz --no-env byte-identical stdout parity (skippable under sanitizer runs)
    if [ "$SKIP_EMBED" = "1" ]; then
        g4="SKIP"
    elif "$ARCH_UTILS_BIN" perlz --no-env $inc_flags "$f" >"$TMP_DIR/g4.out" 2>"$TMP_DIR/g4.err"; then
        if cmp -s "$TMP_DIR/g3.out" "$TMP_DIR/g4.out"; then
            g4="OK"
        fi
    fi

    if [ "$g1" = "OK" ] && [ "$g2" = "OK" ] && [ "$g3" = "OK" ] && [ "$g4" = "OK" -o "$g4" = "SKIP" ]; then
        overall="PASS"
        passed_suites=$((passed_suites + 1))
    else
        failed_suites=$((failed_suites + 1))
    fi

    printf "%-28s | aderegt=%-4s | parse=%-4s | run=%-9s | embed=%-4s | %s\n" \
        "$base" "$g1" "$g2" "$run_stat" "$g4" "$overall" >> "$PROOF_FILE"

    if [ "$overall" != "PASS" ]; then
        printf "FAIL [%s] g1=%s g2=%s g3=%s g4=%s\n" "$base" "$g1" "$g2" "$g3" "$g4" >&2
        [ "$g1" != "OK" ] && cat "$TMP_DIR/g1.out" "$TMP_DIR/g1.err" >&2
        [ "$g2" != "OK" ] && cat "$TMP_DIR/g2.out" "$TMP_DIR/g2.err" >&2
        [ "$g3" != "OK" ] && cat "$TMP_DIR/g3.out" "$TMP_DIR/g3.err" >&2
        [ "$g4" != "OK" ] && [ "$g4" != "SKIP" ] && cat "$TMP_DIR/g4.out" "$TMP_DIR/g4.err" >&2
    fi
done

# Negative Diagnostic Fixtures (must fail cleanly with 0 < rc < 128 — NEVER crash!)
neg_total=4
neg_pass=0
neg_fail=0

# NEG 01: strict undeclared lexical
set +e
"$PERLZ_BIN" --no-env --parse-only "$FIX_DIR/neg_01_strict_undef.pl" >"$TMP_DIR/n1.out" 2>"$TMP_DIR/n1.err"
n1_rc=$?
set -e
if [ "$n1_rc" -ne 0 ] && [ "$n1_rc" -lt 128 ] && \
   grep -q 'error:' "$TMP_DIR/n1.err" && grep -q 'undeclared_var' "$TMP_DIR/n1.err"; then
    neg_pass=$((neg_pass + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | PASS\n" "NEG_01_strict_undef" "$n1_rc" "file:line:col:error" >> "$PROOF_FILE"
else
    neg_fail=$((neg_fail + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | FAIL\n" "NEG_01_strict_undef" "$n1_rc" "unexpected" >> "$PROOF_FILE"
    cat "$TMP_DIR/n1.out" "$TMP_DIR/n1.err" >&2
fi

# NEG 02: delimiter mismatch (both a-de-regt scan -Werror and perlz --parse-only)
set +e
"$ADEREGT_BIN" scan -Werror --no-color "$FIX_DIR/neg_02_delim_mismatch.pl" >"$TMP_DIR/n2a.out" 2>"$TMP_DIR/n2a.err"
n2a_rc=$?
"$PERLZ_BIN" --no-env --parse-only "$FIX_DIR/neg_02_delim_mismatch.pl" >"$TMP_DIR/n2p.out" 2>"$TMP_DIR/n2p.err"
n2p_rc=$?
set -e
if [ "$n2a_rc" -ne 0 ] && [ "$n2a_rc" -lt 128 ] && \
   [ "$n2p_rc" -ne 0 ] && [ "$n2p_rc" -lt 128 ] && \
   grep -q 'error:' "$TMP_DIR/n2a.out" && grep -q '\^!' "$TMP_DIR/n2a.out" && \
   grep -q 'error:' "$TMP_DIR/n2p.err"; then
    neg_pass=$((neg_pass + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | PASS\n" "NEG_02_delim_mismatch" "$n2p_rc" "file:line:col:error^!" >> "$PROOF_FILE"
else
    neg_fail=$((neg_fail + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | FAIL\n" "NEG_02_delim_mismatch" "$n2p_rc" "unexpected" >> "$PROOF_FILE"
    cat "$TMP_DIR/n2a.out" "$TMP_DIR/n2a.err" "$TMP_DIR/n2p.out" "$TMP_DIR/n2p.err" >&2
fi

# NEG 03: malformed regex pattern (both a-de-regt scan -Werror and perlz --parse-only)
set +e
"$ADEREGT_BIN" scan -Werror --no-color "$FIX_DIR/neg_03_bad_regex.pl" >"$TMP_DIR/n3a.out" 2>"$TMP_DIR/n3a.err"
n3a_rc=$?
"$PERLZ_BIN" --no-env --parse-only "$FIX_DIR/neg_03_bad_regex.pl" >"$TMP_DIR/n3p.out" 2>"$TMP_DIR/n3p.err"
n3p_rc=$?
set -e
if [ "$n3a_rc" -ne 0 ] && [ "$n3a_rc" -lt 128 ] && \
   [ "$n3p_rc" -ne 0 ] && [ "$n3p_rc" -lt 128 ] && \
   grep -q 'error:' "$TMP_DIR/n3a.out" && grep -q 'error:' "$TMP_DIR/n3p.err"; then
    neg_pass=$((neg_pass + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | PASS\n" "NEG_03_bad_regex" "$n3p_rc" "file:line:col:error" >> "$PROOF_FILE"
else
    neg_fail=$((neg_fail + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | FAIL\n" "NEG_03_bad_regex" "$n3p_rc" "unexpected" >> "$PROOF_FILE"
    cat "$TMP_DIR/n3a.out" "$TMP_DIR/n3a.err" "$TMP_DIR/n3p.out" "$TMP_DIR/n3p.err" >&2
fi

# NEG 04: implicit '.' blocked even when running inside fixtures/ where MockMod.pm lives
set +e
(cd "$FIX_DIR" && "$PERLZ_BIN" --no-env neg_04_no_implicit_dot.pl >"$TMP_DIR/n4p.out" 2>"$TMP_DIR/n4p.err")
n4p_rc=$?
if [ "$SKIP_EMBED" = "1" ]; then
    n4e_rc=1
else
    (cd "$FIX_DIR" && "$ARCH_UTILS_BIN" perlz --no-env neg_04_no_implicit_dot.pl >"$TMP_DIR/n4e.out" 2>"$TMP_DIR/n4e.err")
    n4e_rc=$?
fi
set -e
if [ "$n4p_rc" -ne 0 ] && [ "$n4p_rc" -lt 128 ] && \
   [ "$n4e_rc" -ne 0 ] && [ "$n4e_rc" -lt 128 ]; then
    neg_pass=$((neg_pass + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | PASS\n" "NEG_04_no_implicit_dot" "$n4p_rc" "module_blocked" >> "$PROOF_FILE"
else
    neg_fail=$((neg_fail + 1))
    printf "%-28s | exit=%-7d | diag=%-22s | FAIL\n" "NEG_04_no_implicit_dot" "$n4p_rc" "unexpected" >> "$PROOF_FILE"
    cat "$TMP_DIR/n4p.out" "$TMP_DIR/n4p.err" >&2
fi

# Dedicated PERLZ_PATH positive check (without --no-env)
pp_status="FAIL"
if PERLZ_PATH="$FIX_DIR" "$PERLZ_BIN" -e 'use MockMod; print mock_tag();' >"$TMP_DIR/pp.out" 2>"$TMP_DIR/pp.err"; then
    pp_got=$(cat "$TMP_DIR/pp.out")
    if [ "$pp_got" = "MOCK-LAYER0" ]; then
        pp_status="OK"
    fi
fi
if [ "$pp_status" != "OK" ]; then
    failed_suites=$((failed_suites + 1))
    printf "FAIL [PERLZ_PATH_LOAD] expected MOCK-LAYER0\n" >&2
    cat "$TMP_DIR/pp.out" "$TMP_DIR/pp.err" >&2
fi

{
    printf -- "---------------------------\n"
    printf "SUITES: %d/%d PASS | NEGATIVE: %d/%d PASS | PERLZ_PATH=%s\n" \
        "$passed_suites" "$total_suites" "$neg_pass" "$neg_total" "$pp_status"
} >> "$PROOF_FILE"

if [ "$failed_suites" -ne 0 ] || [ "$neg_fail" -ne 0 ] || [ "$total_suites" -eq 0 ]; then
    exit 1
fi
exit 0
