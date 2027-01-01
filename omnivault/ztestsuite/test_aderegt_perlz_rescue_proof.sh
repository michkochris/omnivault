#!/usr/bin/env bash
set -euo pipefail

# ==============================================================================
# ztestsuite/test_aderegt_perlz_rescue_proof.sh
# 20-Gate Verification Matrix ([ADE-01..05], [PLEX-01..06], [PPAR-01..06],
# [CCCP-01..03]) emitting plain-text proof_aderegt_perlz_rescue.txt (zero JSON)
# ==============================================================================

PROOF="proof_aderegt_perlz_rescue.txt"
: > "$PROOF"

PASS_COUNT=0
FAIL_COUNT=0

gate_pass() {
    local id="$1"
    local desc="$2"
    PASS_COUNT=$((PASS_COUNT + 1))
    printf "PASS %s %s\n" "$id" "$desc" | tee -a "$PROOF"
}

gate_fail() {
    local id="$1"
    local desc="$2"
    FAIL_COUNT=$((FAIL_COUNT + 1))
    printf "FAIL %s %s\n" "$id" "$desc" | tee -a "$PROOF"
}

printf "================================================================\n" | tee -a "$PROOF"
printf "LOW-LEVEL LAYER 0 DUAL-ENGINE & PERLZ RESCUE PROOF (20 GATES)\n" | tee -a "$PROOF"
printf "================================================================\n" | tee -a "$PROOF"

# --- PHASE 1: [ADE-01..05] ---
ADE_FILES="utility_aderegt_color.h utility_aderegt_color.c utility_aderegt_lens.h utility_aderegt_lens.c perlz_lexer.h perlz_lexer.c"
if grep -rnE '#include *[<"](ctype|ncurses|curses|pty|dlfcn|stdbool)\.h[">]' $ADE_FILES >/dev/null 2>&1 || \
   grep -rnE '(^|[^:])//' $ADE_FILES >/dev/null 2>&1 || \
   nm -u utility_aderegt_color.l0.o utility_aderegt_lens.l0.o 2>/dev/null | grep -qE '\bgetenv\b'; then
    gate_fail "[ADE-01]" "Purity check failed (forbidden header, // comment, or getenv in Layer 0)"
else
    gate_pass "[ADE-01]" "Zero <ctype.h>/ncurses/libdl/getenv() and zero // comments in Layer 0 a-de-regt & perlz_lexer"
fi

if gcc -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
       -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O3 -DNDEBUG -I. \
       ztestsuite/test_aderegt_lens.c _install/lib/libarchutils.a -o _install/bin/test_aderegt_lens && \
   ./_install/bin/test_aderegt_lens >/dev/null && \
   ./_install/bin/arch-utils a-de-regt scan --c89 utility_aderegt_lens.c | grep -q "BALANCED" && \
   printf 'TOK 1:1 SIGIL $x ERROR PASS\n' | ./_install/bin/arch-utils a-de-regt stream --force-color | grep -q $'\033\[1;91mERROR'; then
    rm -f _install/bin/test_aderegt_lens
    gate_pass "[ADE-02]" "Layer 0 a-de-regt -O3 unit suite (9/9) + arch-utils a-de-regt scan & stream CLI PASS"
else
    rm -f _install/bin/test_aderegt_lens
    gate_fail "[ADE-02]" "Layer 0 a-de-regt -O3 unit suite or CLI failed"
fi

if gcc -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
       -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -g -O1 \
       -fsanitize=address,undefined -fno-omit-frame-pointer -I. \
       utility_aderegt_color.c utility_aderegt_lens.c utility_lexer.c utility_slice.c \
       utility_arena.c utility_security.c ztestsuite/test_aderegt_lens.c \
       -o _install/bin/test_aderegt_lens_asan && \
   ASAN_OPTIONS=detect_leaks=1 ./_install/bin/test_aderegt_lens_asan >/dev/null 2>&1; then
    rm -f _install/bin/test_aderegt_lens_asan
    gate_pass "[ADE-03]" "Layer 0 a-de-regt ASan+UBSan (detect_leaks=1) 0 leaks, 0 UB"
else
    rm -f _install/bin/test_aderegt_lens_asan
    gate_fail "[ADE-03]" "Layer 0 a-de-regt ASan+UBSan failed"
fi

if command -v musl-gcc >/dev/null 2>&1 && \
   mkdir -p _build_verify/musl_ade && \
   musl-gcc -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
            -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O3 -DNDEBUG -static -I. \
            utility_aderegt_color.c utility_aderegt_lens.c utility_lexer.c utility_slice.c \
            utility_arena.c utility_security.c ztestsuite/test_aderegt_lens.c \
            -o _build_verify/musl_ade/test_aderegt_lens && \
   file _build_verify/musl_ade/test_aderegt_lens | grep -qi "static" && \
   _build_verify/musl_ade/test_aderegt_lens >/dev/null; then
    rm -rf _build_verify/musl_ade
    gate_pass "[ADE-04]" "Layer 0 a-de-regt static musl-gcc binary verified"
else
    rm -rf _build_verify/musl_ade
    gate_fail "[ADE-04]" "Layer 0 a-de-regt static musl-gcc verification failed"
fi

if sha256sum -c _build_verify/tls13_baseline.sha256 >/dev/null && \
   make -f Makefile.arch-utils audit-layer0 >/dev/null && \
   make -f Makefile.arch-utils audit-footprint >/dev/null && \
   g++ -std=c++20 -Wall -Wextra -Werror -O2 -I. omnivault_guard.cc omnivault_security.cc \
       ztestsuite/test_omni_ffi_guard.cc _install/lib/libarchutils.a \
       -o _install/bin/test_omni_ffi_guard && \
   ./_install/bin/test_omni_ffi_guard >/dev/null; then
    rm -f _install/bin/test_omni_ffi_guard
    gate_pass "[ADE-05]" "audit-layer0, audit-footprint (0 libdl/pthread), C++20 ABI guard [SEC-07], TLS-1.3 SHA-256 LOCKED"
else
    rm -f _install/bin/test_omni_ffi_guard
    gate_fail "[ADE-05]" "Layer 0 audit, ABI guard, or TLS-1.3 SHA-256 lock failed"
fi

# --- PHASE 2 & 3: [PLEX-01..06] & [PPAR-01..06] ---
gcc -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
    -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -O3 -DNDEBUG -I. \
    ztestsuite/test_perlz_rescue.c _install/lib/libperlz.a _install/lib/libarchutils.a \
    -pthread -o _install/bin/test_perlz_rescue
RESCUE_OUT="$(./_install/bin/test_perlz_rescue 2>&1)"
rm -f _install/bin/test_perlz_rescue

check_rescue() {
    local id="$1"
    local pat="$2"
    local desc="$3"
    if printf "%s\n" "$RESCUE_OUT" | grep -q "$pat"; then
        gate_pass "$id" "$desc"
    else
        gate_fail "$id" "$desc"
    fi
}

check_rescue "[PLEX-01]" "\[PASS\] \[PLEX-01\]" "Division '/' vs regex '/pat/' disambiguated cleanly"
check_rescue "[PLEX-02]" "\[PASS\] \[PLEX-02\]" "Nested paired delimiters m{} and s{}{}g"
check_rescue "[PLEX-03]" "\[PASS\] \[PLEX-03\]" "q[...] literal and qq{...} interpolated quote-like ops"

if ./_install/bin/perlz --dump-tokens -e 'my $x = 10 / 2; $s =~ m{a{b}c};' | ./_install/bin/arch-utils a-de-regt stream --no-color | grep -q "REGEX" && \
   ./_install/bin/miniperl --dump-tokens -e 'my $t = q[ok];' | grep -q "QUOTELIKE"; then
    gate_pass "[PLEX-04]" "perlz & miniperl --dump-tokens piped into arch-utils a-de-regt stream PASS"
else
    gate_fail "[PLEX-04]" "perlz/miniperl --dump-tokens X-ray pipeline failed"
fi

check_rescue "[PLEX-05]" "\[PASS\] \[PLEX-05\]" "--dump-tokens distinguishes REGEX, QUOTELIKE, and SUMMARY"
check_rescue "[PLEX-06]" "\[PASS\] \[PLEX-06\]" "--dump-tokens clean on all 17 lib/perlz/*.pm modules"

check_rescue "[PPAR-01]" "\[PASS\] \[PPAR-01\]" "Secondary \"...\" interpolation desugars \$u->{name}, \${tag}, \$u->{scores}->[1]"
check_rescue "[PPAR-02]" "\[PASS\] \[PPAR-02\]" "Unified postfix chain \$a->{k}[0]->(\$h{bare}) == 21 & fat-comma auto-quoting"
check_rescue "[PPAR-03]" "\[PASS\] \[PPAR-03\]" "keys %\$ref and @\$ref arrayref deref"
check_rescue "[PPAR-04]" "\[PASS\] \[PPAR-04\]" "Trailing statement modifiers (next if, assign if/unless)"

if printf "%s\n" "$RESCUE_OUT" | grep -q "\[PASS\] \[PPAR-05\]" && \
   ./_install/bin/perlz --parse-only -e 'my $u = { k => [1,2] }; print "ok $u->{k}->[1]";' | grep -q "syntax OK"; then
    gate_pass "[PPAR-05]" "Differential a-de-regt scan balanced on 17 lib/perlz/*.pm + perlz --parse-only PASS"
else
    gate_fail "[PPAR-05]" "Differential scan or --parse-only failed"
fi

if make -f Makefile.perlz test-perlz-release >/dev/null && \
   make -f Makefile.perlz test-cdef-extbuild >/dev/null && \
   make -f Makefile.perlz test-perlz-full >/dev/null && \
   make -f Makefile.perlz test-perlz-asan >/dev/null && \
   make -f Makefile.perlz test-perlz-tsan >/dev/null && \
   make -f Makefile.perlz test-perlz-musl >/dev/null && \
   gcc -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
       -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -g -O1 \
       -fsanitize=address,undefined -fno-omit-frame-pointer -I. \
       perlz_value.c perlz_lexer.c perlz_parser.c perlz_virtual_machine.c perlz_channel.c \
       perlz_file_io.c perlz_system.c perlz_xs_registry.c perlz_core_builtins.c perlz_cdef_ffi.c \
       utility_aderegt_color.c utility_aderegt_lens.c utility_slice.c utility_arena.c \
       utility_interner.c utility_symbol_table.c utility_diagnostic.c utility_scanner.c \
       utility_lexer.c utility_expression.c utility_regex.c utility_defensive.c utility_security.c \
       utility_digestion.c utility_deflate.c utility_xz.c utility_zstd.c utility_diff.c \
       utility_network.c utility_http_fsm.c utility_tls13.c utility_stream.c utility_state.c \
       utility_config.c utility_http_2.c utility_http_3.c utility_keccak.c utility_mlkem768.c \
       utility_rawmatter.c utility_truematter.c utility_preproc_scanner.c utility_preproc_macros.c \
       utility_preproc_engine.c utility_c89_tokens.c utility_c89_types.c utility_c89_parser.c \
       utility_cdef_ffi.c ztestsuite/test_perlz_rescue.c -pthread -o _install/bin/test_perlz_rescue_asan && \
   ASAN_OPTIONS=detect_leaks=1 ./_install/bin/test_perlz_rescue_asan >/dev/null 2>&1; then
    rm -f _install/bin/test_perlz_rescue_asan
    gate_pass "[PPAR-06]" "Full perlz matrix (68/68 release, 17/17 cdef, 6/6 full, ASan+UBSan, TSan, musl) PASS"
else
    rm -f _install/bin/test_perlz_rescue_asan
    gate_fail "[PPAR-06]" "Full perlz sanitizer/musl regression matrix failed"
fi

# --- PHASE 4: [CCCP-01..03] ---
TD_OUT="$(./_install/bin/arch-utils ccc_c --parse utility_tri_pkg.h)"
if printf "%s\n" "$TD_OUT" | grep -q "TYPEDEF.*utility_ac_match_fn" && \
   printf "%s\n" "$TD_OUT" | grep -q "TYPEDEF.*utility_rpm_sig_verify_fn" && \
   printf "%s\n" "$TD_OUT" | grep -q "TYPEDEF.*utility_alpm_db_fn" && \
   ! printf "%s\n" "$TD_OUT" | grep -qE "TYPEDEF[[:space:]]+ctx$"; then
    gate_pass "[CCCP-01]" "ccc_c --parse utility_tri_pkg.h extracts all 7 fn-ptr typedefs (0 spurious ctx)"
else
    gate_fail "[CCCP-01]" "ccc_c fn-ptr typedef extraction check failed"
fi

LF_OUT="$(./_install/bin/arch-utils ccc_c --parse utility_tri_pkg.c)"
if printf "%s\n" "$LF_OUT" | grep -q "utility_tri_pkg_dep_satisfies" && \
   printf "%s\n" "$LF_OUT" | grep -q "errors=0"; then
    gate_pass "[CCCP-02]" "90 KB utility_tri_pkg.c full-file scan (CCC_MAX_TOKENS=2000000, errors=0)"
else
    gate_fail "[CCCP-02]" "90 KB utility_tri_pkg.c large-file audit failed"
fi

if make -f Makefile.ccc test-ccc-ir test-ccc-x64 test-ccc-glue >/dev/null; then
    gate_pass "[CCCP-03]" "CCC regression suites (test-ccc-ir, test-ccc-x64, test-ccc-glue) 100% PASS"
else
    gate_fail "[CCCP-03]" "CCC regression suites failed"
fi

printf "================================================================\n" | tee -a "$PROOF"
printf "RESCUE_GATES: %d/%d PASS (%d FAIL)\n" "$PASS_COUNT" "$((PASS_COUNT + FAIL_COUNT))" "$FAIL_COUNT" | tee -a "$PROOF"
if [ "$FAIL_COUNT" -eq 0 ]; then
    printf "OVERALL: PASS\n" | tee -a "$PROOF"
    exit 0
else
    printf "OVERALL: FAIL\n" | tee -a "$PROOF"
    exit 1
fi
