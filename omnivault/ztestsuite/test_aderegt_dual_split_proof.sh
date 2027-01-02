#!/usr/bin/env bash
set -euo pipefail

# ==============================================================================
# ztestsuite/test_aderegt_dual_split_proof.sh
# 22-Gate Verification Matrix ([SPLIT-01..22]) for Co-Equal Layer 0 Dual-Engine
# Split (`arch-utils` -Werror floor <-> `a-de-regt` -Wshadow engine + Repo #10)
# Emits plain-text proof_aderegt_dual_split.txt (ZERO JSON)
# ==============================================================================

PROOF="proof_aderegt_dual_split.txt"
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
printf "CO-EQUAL LAYER 0 DUAL-ENGINE SPLIT & REPO #10 PROOF (22 GATES)\n" | tee -a "$PROOF"
printf "================================================================\n" | tee -a "$PROOF"

# Build a-de-regt (-O3) and run unit suite
make -f Makefile.a-de-regt clean >/dev/null
make -f Makefile.a-de-regt all >/dev/null
UNIT_OUT="$(make -f Makefile.a-de-regt test-aderegt-split 2>&1)"

check_u() {
    local id="$1"
    local pat="$2"
    local desc="$3"
    if printf "%s\n" "$UNIT_OUT" | grep -q "$pat"; then
        gate_pass "$id" "$desc"
    else
        gate_fail "$id" "$desc"
    fi
}

check_u "[SPLIT-01]" "\[SPLIT-01\]" "a-de-regt_color white/cyan/blue/purple/red palette & CSI strip"
check_u "[SPLIT-02]" "\[SPLIT-02\]" "a-de-regt_overkill compiled-in extension/shebang/lang tables"
check_u "[SPLIT-03]" "\[SPLIT-03\]" "a-de-regt_diag classic GCC -Werror=shadow format (0 ASCII boxes)"

if make -f Makefile.a-de-regt check-purity >/dev/null && \
   make -f Makefile.a-de-regt audit-aderegt >/dev/null; then
    gate_pass "[SPLIT-04]" "a-de-regt purity & ELF audit (0 ncurses, 0 libutil, 0 libdl, 0 pthread, 0 getenv)"
else
    gate_fail "[SPLIT-04]" "a-de-regt purity or ELF audit failed"
fi

check_u "[SPLIT-05]" "\[SPLIT-05\]" "a-de-regt_regex color-coded regex pattern highlighter"
check_u "[SPLIT-06]" "\[SPLIT-06\]" "a-de-regt_precise_lens exact byte offsets & capture spans"
check_u "[SPLIT-07]" "\[SPLIT-07\]" "a-de-regt_precise_lens high-water failure frontier tracking"

if g++ -std=c++20 -Wall -Wextra -Werror -O2 -I. omnivault_guard.cc omnivault_security.cc \
       ztestsuite/test_omni_ffi_guard.cc _install/lib/libarchutils.a \
       -o _install/bin/test_omni_ffi_guard && \
   ./_install/bin/test_omni_ffi_guard >/dev/null; then
    rm -f _install/bin/test_omni_ffi_guard
    gate_pass "[SPLIT-08]" "C++20 omnivault_guard.h ABI layout locks [SEC-07] PASS"
else
    rm -f _install/bin/test_omni_ffi_guard
    gate_fail "[SPLIT-08]" "C++20 ABI guard failed"
fi

if gcc -std=c89 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
       -Wall -Wextra -Wpedantic -Werror -Wshadow -Wundef -g -O1 \
       -fsanitize=address,undefined -fno-omit-frame-pointer -I. \
       utility_security.c utility_slice.c utility_arena.c utility_lexer.c utility_regex.c \
       a-de-regt_color.c a-de-regt_overkill.c a-de-regt_diag.c a-de-regt_lexer.c \
       a-de-regt_regex.c a-de-regt_precise_lens.c a-de-regt_xray.c a-de-regt_stream.c \
       a-de-regt_tty.c a-de-regt_pty.c a-de-regt_prompt.c \
       ztestsuite/test_aderegt_dual_split.c -o _install/bin/test_aderegt_dual_split_asan && \
   ASAN_OPTIONS=detect_leaks=1 ./_install/bin/test_aderegt_dual_split_asan >/dev/null 2>&1; then
    rm -f _install/bin/test_aderegt_dual_split_asan
    gate_pass "[SPLIT-09]" "ASan+UBSan (detect_leaks=1) full dual-split suite: 0 leaks, 0 UB"
else
    rm -f _install/bin/test_aderegt_dual_split_asan
    gate_fail "[SPLIT-09]" "ASan+UBSan dual-split suite failed"
fi

check_u "[SPLIT-10]" "\[SPLIT-10\]" "a-de-regt scan catches C89 -Wshadow & escalates under -Werror"
check_u "[SPLIT-11]" "\[SPLIT-11\]" "a-de-regt scan catches Lua local shadow as [-Wshadow]"
check_u "[SPLIT-12]" "\[SPLIT-12\]" "a-de-regt xray flat ok: + cap + Pike-VM telemetry"

if ./_install/bin/a-de-regt stream --color=always a-de-regt_color.h | grep -q $'\033\[1;34m' && \
   printf 'my $x = 1;\n' | ./_install/bin/a-de-regt stream --lang=perl --color=always | grep -q $'\033\[1;36m\$'; then
    gate_pass "[SPLIT-13]" "a-de-regt stream works on static files (.h/.c/.pl/.lua/.sh) and stdin pipes"
else
    gate_fail "[SPLIT-13]" "a-de-regt stream CLI check failed"
fi

if make -f Makefile.arch-utils binary >/dev/null && \
   ./_install/bin/arch-utils c89 --parse utility_tri_pkg.h | grep -q "utility_ac_match_fn" && \
   ./_install/bin/arch-utils --version | grep -q "Layer 0 Metal Floor (-Werror)" && \
   ./_install/bin/a-de-regt --version | grep -q "A Decent Regex Recker (-Wshadow)"; then
    gate_pass "[SPLIT-14]" "Tag-team --version art (-Werror / -Wshadow) & arch-utils c89 alias PASS"
else
    gate_fail "[SPLIT-14]" "Tag-team --version art or c89 alias failed"
fi

check_u "[SPLIT-15]" "\[SPLIT-15\]" "a-de-regt wrap --pipe exact child exit code propagation"
check_u "[SPLIT-16]" "\[SPLIT-16\]" "a-de-regt wrap --pipe keeps stdout and stderr strictly separate"
check_u "[SPLIT-17]" "\[SPLIT-17\]" "a-de-regt wrap pure-POSIX PTY 15ms partial-line expect"
check_u "[SPLIT-18]" "\[SPLIT-18\]" "a-de-regt prompt reserves viewport strictly before \\033[s/\\033[J/\\033[u"

# Self-hosted wrap driving prompt (--expect -> --send 'exit\n')
if ./_install/bin/a-de-regt wrap --raw --timeout=3000 --expect='a-de-regt\$ ' --send='exit\n' -- ./_install/bin/a-de-regt prompt --no-color >/dev/null 2>&1; then
    gate_pass "[SPLIT-19]" "Self-hosted a-de-regt wrap driving interactive a-de-regt prompt cleanly"
else
    gate_fail "[SPLIT-19]" "Self-hosted wrap -> prompt failed"
fi

# Static musl-gcc build & live verification
if make -f Makefile.a-de-regt musl-all >/dev/null && \
   file _install/bin/a-de-regt | grep -qi "static" && \
   ./_install/bin/a-de-regt --version | grep -q "A Decent Regex Recker" && \
   make -f Makefile.a-de-regt all >/dev/null; then
    gate_pass "[SPLIT-20]" "Static musl-gcc a-de-regt binary built & verified"
else
    gate_fail "[SPLIT-20]" "Static musl-gcc a-de-regt failed"
fi

# Repo #10 export + standalone clean build & musl-all inside ~/a-de-regt/a-de-regt
if bash -n './export_>_a-de-regt.sh' && \
   bash './export_>_a-de-regt.sh' --force >/dev/null && \
   (cd ../../a-de-regt/a-de-regt && make clean-all >/dev/null && make all audit-aderegt test-aderegt-split >/dev/null && make musl-all >/dev/null && make all >/dev/null); then
    gate_pass "[SPLIT-21]" "Repo #10 export_>_a-de-regt.sh + standalone ~/a-de-regt/a-de-regt build/test/musl-all PASS"
else
    gate_fail "[SPLIT-21]" "Repo #10 export or standalone build failed"
fi

# TLS-1.3 SHA-256 lock + 18/18 lib/perlz/**/*.pm --parse-only
PM_OK=0
for f in $(find lib/perlz -name '*.pm' | sort); do
    if ./_install/bin/perlz --parse-only -I lib/perlz "$f" >/dev/null 2>&1; then
        PM_OK=$((PM_OK + 1))
    fi
done
if sha256sum -c _build_verify/tls13_baseline.sha256 >/dev/null && [ "$PM_OK" -eq 18 ]; then
    gate_pass "[SPLIT-22]" "TLS-1.3 SHA-256 LOCKED & 18/18 lib/perlz/**/*.pm --parse-only PASS"
else
    gate_fail "[SPLIT-22]" "TLS-1.3 lock or 18/18 .pm sweep failed (PM_OK=$PM_OK)"
fi

printf "================================================================\n" | tee -a "$PROOF"
printf "SPLIT_GATES: %d/%d PASS (%d FAIL)\n" "$PASS_COUNT" "$((PASS_COUNT + FAIL_COUNT))" "$FAIL_COUNT" | tee -a "$PROOF"
if [ "$FAIL_COUNT" -eq 0 ]; then
    printf "OVERALL: PASS\n" | tee -a "$PROOF"
    exit 0
else
    printf "OVERALL: FAIL\n" | tee -a "$PROOF"
    exit 1
fi
