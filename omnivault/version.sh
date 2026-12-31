#!/usr/bin/env bash
# ==============================================================================
# version.sh — LFS-Style Host Toolchain & Build Environment Verification
# ==============================================================================
# Checks core GNU/Linux build utilities, optional Clang/LLVM & static musl
# toolchains, and performs live ANSI C89 / C++20 compiler sanity tests.
# ==============================================================================
set -u

export LC_ALL=C

C_CYAN='\033[1;36m'
C_WHT='\033[1;37m'
C_GRN='\033[1;32m'
C_YLW='\033[1;33m'
C_RED='\033[1;31m'
C_DIM='\033[2m'
C_RST='\033[0m'

if [ ! -t 1 ] || [ -n "${NO_COLOR:-}" ]; then
    C_CYAN=''; C_WHT=''; C_GRN=''; C_YLW=''; C_RED=''; C_DIM=''; C_RST=''
fi

FAIL=0

check_req() {
    local label="$1"
    local cmd="$2"
    local ver=""
    if command -v "$cmd" >/dev/null 2>&1; then
        ver="$("$cmd" --version 2>&1 | head -n 1)"
        printf "  ${C_GRN}[  OK  ]${C_RST} ${C_WHT}%-14s${C_RST} %s\n" "$label" "$ver"
    else
        printf "  ${C_RED}[ FAIL ]${C_RST} ${C_WHT}%-14s${C_RST} not found (run ./basic_depends.sh)\n" "$label"
        FAIL=1
    fi
}

check_opt() {
    local label="$1"
    local cmd="$2"
    local hint="$3"
    local ver=""
    if command -v "$cmd" >/dev/null 2>&1; then
        ver="$("$cmd" --version 2>&1 | head -n 1)"
        printf "  ${C_CYAN}[  OK  ]${C_RST} ${C_WHT}%-14s${C_RST} %s\n" "$label" "$ver"
    else
        printf "  ${C_DIM}[ SKIP ]${C_RST} ${C_WHT}%-14s${C_RST} ${C_DIM}not installed (%s)${C_RST}\n" "$label" "$hint"
    fi
}

printf "${C_CYAN}==============================================================================${C_RST}\n"
printf "${C_CYAN}  [ ${C_WHT}Host System & Toolchain Verification (LFS-Style)${C_CYAN} ]${C_RST}\n"
printf "${C_CYAN}==============================================================================${C_RST}\n"
printf "  ${C_CYAN}Kernel:${C_RST}  %s\n" "$(uname -srmo 2>/dev/null || uname -a)"
if [ -r /etc/os-release ]; then
    OS_PRETTY="$(sed -n 's/^PRETTY_NAME=//p' /etc/os-release | tr -d '"' | head -n 1)"
    printf "  ${C_CYAN}Distro:${C_RST}  %s\n" "${OS_PRETTY:-unknown}"
fi
printf "  ${C_CYAN}/bin/sh:${C_RST} %s\n\n" "$(readlink -f /bin/sh 2>/dev/null || echo /bin/sh)"

printf "${C_CYAN}==>${C_RST} ${C_WHT}Core GNU / POSIX Build Tools (Required)${C_RST}\n"
check_req "Bash"      "bash"
check_req "GCC"       "gcc"
check_req "G++"       "g++"
check_req "Binutils"  "ld"
check_req "Make"      "make"
check_req "AR"        "ar"
check_req "Strip"     "strip"
check_req "NM"        "nm"
check_req "Readelf"   "readelf"
check_req "Awk"       "awk"
check_req "Sed"       "sed"
check_req "Grep"      "grep"
check_req "Diff"      "diff"
check_req "Patch"     "patch"
check_req "Tar"       "tar"
check_req "M4"        "m4"
check_req "File"      "file"

printf "\n${C_CYAN}==>${C_RST} ${C_WHT}Optional Toolchains (Clang NOS / Static musl / TCC)${C_RST}\n"
check_opt "Clang"     "clang"    "run ./clang_depends.sh"
check_opt "Clang++"   "clang++"  "run ./clang_depends.sh"
check_opt "LLD"       "ld.lld"   "run ./clang_depends.sh"
check_opt "musl-gcc"  "musl-gcc" "run ./musl_depends.sh"
check_opt "TCC"       "tcc"      "optional tiny C compiler"

printf "\n${C_CYAN}==>${C_RST} ${C_WHT}Live Compiler Sanity Checks${C_RST}\n"
TMP_DIR="$(mktemp -d 2>/dev/null || echo /tmp/.ver_check_$$)"
mkdir -p "$TMP_DIR"

if command -v gcc >/dev/null 2>&1; then
    if printf 'int main(void) { return 0; }\n' | gcc -std=c89 -Wall -Wextra -Wpedantic -Werror -x c - -o "$TMP_DIR/c89_gcc" 2>/dev/null && "$TMP_DIR/c89_gcc"; then
        printf "  ${C_GRN}[ PASS ]${C_RST} ${C_WHT}gcc -std=c89${C_RST}        compilation & execution OK\n"
    else
        printf "  ${C_RED}[ FAIL ]${C_RST} ${C_WHT}gcc -std=c89${C_RST}        compilation FAILED\n"
        FAIL=1
    fi
fi

if command -v g++ >/dev/null 2>&1; then
    if printf '#include <cstdint>\nint main() { return 0; }\n' | g++ -std=c++20 -x c++ - -o "$TMP_DIR/cxx20_gxx" 2>/dev/null && "$TMP_DIR/cxx20_gxx"; then
        printf "  ${C_GRN}[ PASS ]${C_RST} ${C_WHT}g++ -std=c++20${C_RST}      compilation & execution OK\n"
    else
        printf "  ${C_RED}[ FAIL ]${C_RST} ${C_WHT}g++ -std=c++20${C_RST}      compilation FAILED\n"
        FAIL=1
    fi
fi

if command -v clang >/dev/null 2>&1; then
    if printf 'int main(void) { return 0; }\n' | clang -std=c89 -Wall -Wextra -Wpedantic -Werror -x c - -o "$TMP_DIR/c89_clang" 2>/dev/null && "$TMP_DIR/c89_clang"; then
        printf "  ${C_CYAN}[ PASS ]${C_RST} ${C_WHT}clang -std=c89${C_RST}      compilation & execution OK\n"
    else
        printf "  ${C_YLW}[ WARN ]${C_RST} ${C_WHT}clang -std=c89${C_RST}      compilation failed\n"
    fi
fi

if command -v musl-gcc >/dev/null 2>&1; then
    if printf 'int main(void) { return 0; }\n' | musl-gcc -static -std=c89 -x c - -o "$TMP_DIR/c89_musl" 2>/dev/null && "$TMP_DIR/c89_musl"; then
        printf "  ${C_CYAN}[ PASS ]${C_RST} ${C_WHT}musl-gcc -static${C_RST}    static C89 compilation & execution OK\n"
    else
        printf "  ${C_YLW}[ WARN ]${C_RST} ${C_WHT}musl-gcc -static${C_RST}    static compilation failed\n"
    fi
fi

rm -rf "$TMP_DIR"

printf "${C_CYAN}==============================================================================${C_RST}\n"
if [ "$FAIL" -eq 0 ]; then
    printf "  ${C_GRN}[READY]${C_RST} ${C_WHT}Host environment is verified and ready to build!${C_RST}\n"
else
    printf "  ${C_RED}[ERROR]${C_RST} ${C_WHT}Missing required build tools. Run ./basic_depends.sh first.${C_RST}\n"
fi
printf "${C_CYAN}==============================================================================${C_RST}\n"

exit "$FAIL"
