#!/usr/bin/env bash
# ==============================================================================
# CCC (Clean C89 Compiler Collection) Modular 9-Language Verification Suite
# Usage:
#   test_ccc.sh [BIN] [all|c|cc|java|fortran|go|rust|zig|ada|cobol]
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BIN="${1:-$ROOT_DIR/_install/bin/arch-utils}"
LANG_FILTER="${2:-all}"

if [ ! -x "$BIN" ]; then
    echo "ERROR: executable not found: $BIN" >&2
    exit 1
fi

PASS=0
FAIL=0

check_grep() {
    local label="$1"
    local pattern="$2"
    local file="$3"
    if grep -qE "$pattern" "$file"; then
        printf "  [PASS] %s\n" "$label"
        PASS=$((PASS + 1))
    else
        printf "  [FAIL] %s (missing pattern: %s)\n" "$label" "$pattern" >&2
        FAIL=$((FAIL + 1))
    fi
}

TMP_OUT="/tmp/ccc_test_$$"
mkdir -p "$TMP_OUT"
trap 'rm -rf "$TMP_OUT"' EXIT

run_c() {
    echo "[ccc_c] ANSI C89 eval, massive_test.{h,c}, and compiler_frontend.c self-parse"
    "$BIN" ccc_c --eval '(1UL << 16) + 42U * 3U' > "$TMP_OUT/eval1.out"
    check_grep "ccc_c --eval shift/mul/add == 65662" "=> 65662 \(0x1007e\)" "$TMP_OUT/eval1.out"
    "$BIN" ccc_c --eval '(0xFFU & 0x0FU) == 15U' > "$TMP_OUT/eval2.out"
    check_grep "ccc_c --eval hex bitwise mask == 1" "=> 1 \(0x1\)" "$TMP_OUT/eval2.out"

    "$BIN" ccc_c --parse --stats "$SCRIPT_DIR/massive_test.h" > "$TMP_OUT/h_parse.out"
    check_grep "massive_test.h DEFINE CCC_MASSIVE_TEST_H" "DEFINE[[:space:]]+CCC_MASSIVE_TEST_H" "$TMP_OUT/h_parse.out"
    check_grep "massive_test.h #if constant expr evaluates to 1" "PP_IF[[:space:]]+if.*=> 1" "$TMP_OUT/h_parse.out"
    check_grep "massive_test.h RECORD ccc_mt_token -> struct" "RECORD[[:space:]]+ccc_mt_token.*struct" "$TMP_OUT/h_parse.out"
    check_grep "massive_test.h FUNC_PROTO ccc_mt_checksum (params=2)" "FUNC_PROTO[[:space:]]+ccc_mt_checksum \(params=2\)" "$TMP_OUT/h_parse.out"
    check_grep "massive_test.h zero parse errors" "errors=0" "$TMP_OUT/h_parse.out"

    "$BIN" ccc_c --parse --stats "$SCRIPT_DIR/massive_test.c" > "$TMP_OUT/c_parse.out"
    check_grep "massive_test.c INCLUDE massive_test.h" "INCLUDE.*massive_test\.h" "$TMP_OUT/c_parse.out"
    check_grep "massive_test.c #if math evaluates to 1" "PP_IF[[:space:]]+if.*=> 1" "$TMP_OUT/c_parse.out"
    check_grep "massive_test.c FUNC_DEF ccc_mt_step (params=2)" "FUNC_DEF[[:space:]]+ccc_mt_step \(params=2\)" "$TMP_OUT/c_parse.out"
    check_grep "massive_test.c FUNC_DEF ccc_mt_checksum (params=2)" "FUNC_DEF[[:space:]]+ccc_mt_checksum \(params=2\)" "$TMP_OUT/c_parse.out"
    check_grep "massive_test.c zero parse errors" "errors=0" "$TMP_OUT/c_parse.out"

    "$BIN" ccc_c --parse --stats "$ROOT_DIR/compiler_frontend.c" > "$TMP_OUT/self_parse.out"
    check_grep "compiler_frontend.c self-parse finds ccc_cmd_main" "FUNC_DEF[[:space:]]+ccc_cmd_main \(params=3\)" "$TMP_OUT/self_parse.out"
    check_grep "compiler_frontend.c self-parse zero errors" "errors=0" "$TMP_OUT/self_parse.out"
}

run_cc() {
    echo "[ccc_cc] C++20 / C89 FFI on massive_test.cc"
    "$BIN" ccc_cc --parse --stats "$SCRIPT_DIR/massive_test.cc" > "$TMP_OUT/cc_parse.out"
    check_grep "massive_test.cc MODULE ccc_workbench" "MODULE[[:space:]]+ccc_workbench" "$TMP_OUT/cc_parse.out"
    check_grep "massive_test.cc EXTERN_C FFI boundary" "EXTERN_C[[:space:]]+extern \"C\"" "$TMP_OUT/cc_parse.out"
    check_grep "massive_test.cc FUNC_DEF ccc_mt_ffi_entry (params=2)" "FUNC_DEF[[:space:]]+ccc_mt_ffi_entry \(params=2\)" "$TMP_OUT/cc_parse.out"
    check_grep "massive_test.cc zero parse errors" "errors=0" "$TMP_OUT/cc_parse.out"
}

run_java() {
    echo "[ccc_java] Java AOT (and alias ccc_gcj) on massive_test.java"
    "$BIN" ccc_java --parse --stats "$SCRIPT_DIR/massive_test.java" > "$TMP_OUT/java_parse.out"
    check_grep "massive_test.java PACKAGE org.omnivault.ccc.corpus" "PACKAGE[[:space:]]+org\.omnivault\.ccc\.corpus" "$TMP_OUT/java_parse.out"
    check_grep "massive_test.java RECORD MassivePass -> interface" "RECORD[[:space:]]+MassivePass.*interface" "$TMP_OUT/java_parse.out"
    check_grep "massive_test.java RECORD MassiveTest -> class" "RECORD[[:space:]]+MassiveTest.*class" "$TMP_OUT/java_parse.out"
    check_grep "massive_test.java METHOD main (params=1)" "METHOD[[:space:]]+main \(params=1\)" "$TMP_OUT/java_parse.out"
    check_grep "massive_test.java METHOD describeTarget (params=3)" "METHOD[[:space:]]+describeTarget \(params=3\)" "$TMP_OUT/java_parse.out"
    check_grep "massive_test.java zero parse errors" "errors=0" "$TMP_OUT/java_parse.out"
    "$BIN" ccc_gcj --parse "$SCRIPT_DIR/massive_test.java" > "$TMP_OUT/gcj_alias.out"
    check_grep "ccc_gcj alias resolves to ccc_java" "\[ccc_java --parse\]" "$TMP_OUT/gcj_alias.out"
}

run_fortran() {
    echo "[ccc_fortran] Fortran 90+ on massive_test.f90"
    "$BIN" ccc_fortran --parse --stats "$SCRIPT_DIR/massive_test.f90" > "$TMP_OUT/f90_parse.out"
    check_grep "massive_test.f90 MODULE ccc_math_mod" "MODULE[[:space:]]+ccc_math_mod" "$TMP_OUT/f90_parse.out"
    check_grep "massive_test.f90 IMPORT iso_fortran_env" "IMPORT[[:space:]]+iso_fortran_env" "$TMP_OUT/f90_parse.out"
    check_grep "massive_test.f90 RECORD vec3_t -> type" "RECORD[[:space:]]+vec3_t.*type" "$TMP_OUT/f90_parse.out"
    check_grep "massive_test.f90 FUNC_DEF scale_vec (params=2)" "FUNC_DEF[[:space:]]+scale_vec \(params=2\)" "$TMP_OUT/f90_parse.out"
    check_grep "massive_test.f90 FUNC_DEF dot_vec (params=2)" "FUNC_DEF[[:space:]]+dot_vec \(params=2\)" "$TMP_OUT/f90_parse.out"
    check_grep "massive_test.f90 PACKAGE massive_fortran_demo" "PACKAGE[[:space:]]+massive_fortran_demo" "$TMP_OUT/f90_parse.out"
    check_grep "massive_test.f90 zero parse errors" "errors=0" "$TMP_OUT/f90_parse.out"
}

run_go() {
    echo "[ccc_go] Go on massive_test.go"
    "$BIN" ccc_go --parse --stats "$SCRIPT_DIR/massive_test.go" > "$TMP_OUT/go_parse.out"
    check_grep "massive_test.go PACKAGE ccccorpus" "PACKAGE[[:space:]]+ccccorpus" "$TMP_OUT/go_parse.out"
    check_grep "massive_test.go IMPORT fmt" "IMPORT[[:space:]]+fmt" "$TMP_OUT/go_parse.out"
    check_grep "massive_test.go RECORD LexerStats -> struct" "RECORD[[:space:]]+LexerStats.*struct" "$TMP_OUT/go_parse.out"
    check_grep "massive_test.go RECORD PassRunner -> interface" "RECORD[[:space:]]+PassRunner.*interface" "$TMP_OUT/go_parse.out"
    check_grep "massive_test.go METHOD Summary (params=1)" "METHOD[[:space:]]+Summary \(params=1\)" "$TMP_OUT/go_parse.out"
    check_grep "massive_test.go FUNC_DEF FoldSum (params=3)" "FUNC_DEF[[:space:]]+FoldSum \(params=3\)" "$TMP_OUT/go_parse.out"
    check_grep "massive_test.go zero parse errors" "errors=0" "$TMP_OUT/go_parse.out"
}

run_rust() {
    echo "[ccc_rust] Rust on massive_test.rs"
    "$BIN" ccc_rust --parse --stats "$SCRIPT_DIR/massive_test.rs" > "$TMP_OUT/rs_parse.out"
    check_grep "massive_test.rs MODULE ccc_layer0" "MODULE[[:space:]]+ccc_layer0" "$TMP_OUT/rs_parse.out"
    check_grep "massive_test.rs IMPORT core::ffi::c_int" "IMPORT[[:space:]]+core::ffi::c_int" "$TMP_OUT/rs_parse.out"
    check_grep "massive_test.rs RECORD ArenaView -> struct" "RECORD[[:space:]]+ArenaView.*struct" "$TMP_OUT/rs_parse.out"
    check_grep "massive_test.rs RECORD Emitter -> trait" "RECORD[[:space:]]+Emitter.*trait" "$TMP_OUT/rs_parse.out"
    check_grep "massive_test.rs EXTERN_C Rust<->C89 FFI" "EXTERN_C[[:space:]]+extern \"C\"" "$TMP_OUT/rs_parse.out"
    check_grep "massive_test.rs FUNC_DEF ccc_rust_ffi_checksum (params=2)" "FUNC_DEF[[:space:]]+ccc_rust_ffi_checksum \(params=2\)" "$TMP_OUT/rs_parse.out"
    check_grep "massive_test.rs zero parse errors" "errors=0" "$TMP_OUT/rs_parse.out"
}

run_zig() {
    echo "[ccc_zig] Zig on massive_test.zig"
    "$BIN" ccc_zig --parse --stats "$SCRIPT_DIR/massive_test.zig" > "$TMP_OUT/zig_parse.out"
    check_grep "massive_test.zig IMPORT std" "IMPORT[[:space:]]+std" "$TMP_OUT/zig_parse.out"
    check_grep "massive_test.zig RECORD TargetProfile -> struct" "RECORD[[:space:]]+TargetProfile.*struct" "$TMP_OUT/zig_parse.out"
    check_grep "massive_test.zig RECORD StageKind -> enum" "RECORD[[:space:]]+StageKind.*enum" "$TMP_OUT/zig_parse.out"
    check_grep "massive_test.zig FUNC_DEF ccc_zig_checksum (params=2)" "FUNC_DEF[[:space:]]+ccc_zig_checksum \(params=2\)" "$TMP_OUT/zig_parse.out"
    check_grep "massive_test.zig FUNC_DEF describeStage (params=1)" "FUNC_DEF[[:space:]]+describeStage \(params=1\)" "$TMP_OUT/zig_parse.out"
    check_grep "massive_test.zig zero parse errors" "errors=0" "$TMP_OUT/zig_parse.out"
}

run_ada() {
    echo "[ccc_ada] Ada / GNAT on massive_test.adb"
    "$BIN" ccc_ada --parse --stats "$SCRIPT_DIR/massive_test.adb" > "$TMP_OUT/ada_parse.out"
    check_grep "massive_test.adb IMPORT Ada.Text_IO" "IMPORT[[:space:]]+Ada\.Text_IO" "$TMP_OUT/ada_parse.out"
    check_grep "massive_test.adb PACKAGE Massive_Ada_Test" "PACKAGE[[:space:]]+Massive_Ada_Test" "$TMP_OUT/ada_parse.out"
    check_grep "massive_test.adb RECORD Rescue_State -> type" "RECORD[[:space:]]+Rescue_State.*type" "$TMP_OUT/ada_parse.out"
    check_grep "massive_test.adb FUNC_DEF Log_Status (params=2)" "FUNC_DEF[[:space:]]+Log_Status \(params=2\)" "$TMP_OUT/ada_parse.out"
    check_grep "massive_test.adb FUNC_DEF Mix_Hash (params=3)" "FUNC_DEF[[:space:]]+Mix_Hash \(params=3\)" "$TMP_OUT/ada_parse.out"
    check_grep "massive_test.adb zero parse errors" "errors=0" "$TMP_OUT/ada_parse.out"
}

run_cobol() {
    echo "[ccc_cobol] COBOL on massive_test.cob"
    "$BIN" ccc_cobol --parse --stats "$SCRIPT_DIR/massive_test.cob" > "$TMP_OUT/cob_parse.out"
    check_grep "massive_test.cob IDENTIFICATION -> DIVISION" "SECTION[[:space:]]+IDENTIFICATION.*DIVISION" "$TMP_OUT/cob_parse.out"
    check_grep "massive_test.cob PROCEDURE -> DIVISION" "SECTION[[:space:]]+PROCEDURE.*DIVISION" "$TMP_OUT/cob_parse.out"
    check_grep "massive_test.cob zero parse errors" "errors=0" "$TMP_OUT/cob_parse.out"
}

run_xs() {
    echo "[ccc_xs] Clean-room perlz Tier 3 XS on massive_test.xs + negative fail-closed guards"
    "$BIN" ccc_xs --lex "$SCRIPT_DIR/massive_test.xs" > "$TMP_OUT/xs_lex.out"
    check_grep "massive_test.xs --lex produces tokens" "tokens=[0-9]+" "$TMP_OUT/xs_lex.out"

    "$BIN" ccc_xs --parse "$SCRIPT_DIR/massive_test.xs" > "$TMP_OUT/xs_parse.out"
    check_grep "massive_test.xs PREFIX-stripped Math::Fast::add" "XSUB[[:space:]]+Math::Fast::add -> utility_i64_t \(params=2\)" "$TMP_OUT/xs_parse.out"
    check_grep "massive_test.xs Math::Fast::str_bytes" "XSUB[[:space:]]+Math::Fast::str_bytes -> utility_i64_t \(params=1\)" "$TMP_OUT/xs_parse.out"
    check_grep "massive_test.xs Math::Fast::noop void" "XSUB[[:space:]]+Math::Fast::noop -> void \(params=0\)" "$TMP_OUT/xs_parse.out"
    check_grep "massive_test.xs ambiguous version_tag marked qualified-only" "Math::Extra::version_tag.*qualified-only" "$TMP_OUT/xs_parse.out"
    check_grep "massive_test.xs zero parse errors" "errors=0" "$TMP_OUT/xs_parse.out"

    "$BIN" ccc_xs --emit-c "$SCRIPT_DIR/massive_test.xs" -o "$TMP_OUT/xs_gen.c"
    check_grep "xs_gen.c emits perlz_api_abi.h include" '#include "perlz_api_abi\.h"' "$TMP_OUT/xs_gen.c"
    check_grep "xs_gen.c sanitizes :: in pz_xs_Math_Fast_add" "pz_xs_Math_Fast_add\(" "$TMP_OUT/xs_gen.c"
    check_grep "xs_gen.c NULL-guards const char* return" "RETVAL != NULL" "$TMP_OUT/xs_gen.c"
    check_grep "xs_gen.c emits perlz_xs_register_Math_Fast" "perlz_xs_register_Math_Fast\(" "$TMP_OUT/xs_gen.c"

    # Negative test 1: duplicate XSUB in same PACKAGE after PREFIX stripping
    cat << 'EOF' > "$TMP_OUT/bad_dup.xs"
MODULE = Bad::Dup  PACKAGE = Bad::Dup  PREFIX = bd_
int64_t
bd_add(int64_t a)
int64_t
add(int64_t a)
EOF
    if "$BIN" ccc_xs --parse "$TMP_OUT/bad_dup.xs" > "$TMP_OUT/bad_dup.out" 2>&1; then
        printf "  [FAIL] duplicate XSUB after PREFIX strip should have failed\n" >&2
        FAIL=$((FAIL + 1))
    else
        check_grep "duplicate XSUB after PREFIX strip fails closed" "duplicate XSUB name" "$TMP_OUT/bad_dup.out"
    fi

    # Negative test 2: legacy Perl 5 XS (perl.h / SV* / dTHX / ST(0))
    cat << 'EOF' > "$TMP_OUT/bad_p5.xs"
#include "perl.h"
static void legacy(void) { dTHX; SV *x = ST(0); (void)x; }
MODULE = Bad::P5  PACKAGE = Bad::P5
void
noop(void)
EOF
    if "$BIN" ccc_xs --parse "$TMP_OUT/bad_p5.xs" > "$TMP_OUT/bad_p5.out" 2>&1; then
        printf "  [FAIL] legacy Perl 5 XS should have failed\n" >&2
        FAIL=$((FAIL + 1))
    else
        check_grep "legacy perl.h rejected with migration hint" "legacy Perl 5 XS header rejected" "$TMP_OUT/bad_p5.out"
        check_grep "legacy ST(0) rejected" "ST\(n\) rejected" "$TMP_OUT/bad_p5.out"
        check_grep "legacy SV/dTHX rejected" "Pitfall #9" "$TMP_OUT/bad_p5.out"
    fi
}

echo "========================================================================"
echo " CCC VERIFICATION SUITE (target=$LANG_FILTER | driver=$BIN)"
echo "========================================================================"

case "$LANG_FILTER" in
    all)     run_c; run_cc; run_java; run_fortran; run_go; run_rust; run_zig; run_ada; run_cobol; run_xs ;;
    c)       run_c ;;
    cc)      run_cc ;;
    java)    run_java ;;
    fortran) run_fortran ;;
    go)      run_go ;;
    rust)    run_rust ;;
    zig)     run_zig ;;
    ada)     run_ada ;;
    cobol)   run_cobol ;;
    xs)      run_xs ;;
    *)       echo "ERROR: unknown CCC test language '$LANG_FILTER'" >&2; exit 2 ;;
esac

echo "------------------------------------------------------------------------"
echo " CCC SUITE ($LANG_FILTER): $PASS passed, $FAIL failed"
echo "========================================================================"

if [ "$FAIL" -ne 0 ]; then
    exit 1
fi
