#!/usr/bin/env bash
# ==============================================================================
# clang_depends.sh — Debian / Kali Linux Clang + LLVM Build Dependencies
# ==============================================================================
# Installs the Clang/LLVM NOS toolchain (clang, clang++, lld, llvm) along with
# standard GNU build headers required for strict C89 / C++20 builds.
# Target: Debian (Stable / Testing / Sid) & Kali Linux.
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" 2>/dev/null && pwd)"

C_CYAN='\033[1;36m'
C_WHT='\033[1;37m'
C_GRN='\033[1;32m'
C_RED='\033[1;31m'
C_RST='\033[0m'

if ! command -v apt-get >/dev/null 2>&1; then
    printf "${C_RED}[error]${C_RST} apt-get not found. This script targets Debian / Kali Linux.\n" >&2
    exit 1
fi

SUDO=""
if [ "${EUID:-$(id -u)}" -ne 0 ]; then
    if command -v sudo >/dev/null 2>&1; then
        SUDO="sudo"
    else
        printf "${C_RED}[error]${C_RST} Please run as root or install sudo.\n" >&2
        exit 1
    fi
fi

PKGS=(
    clang
    lld
    llvm
    make
    binutils
    build-essential
    file
)

printf "${C_CYAN}==>${C_RST} ${C_WHT}Installing Debian/Kali Clang + LLVM toolchain dependencies...${C_RST}\n"
$SUDO apt-get update
$SUDO apt-get install -y --no-install-recommends "${PKGS[@]}"

printf "\n${C_GRN}==>${C_RST} ${C_WHT}Toolchain verification:${C_RST}\n"
clang --version | head -n 1
if command -v ld.lld >/dev/null 2>&1; then
    ld.lld --version | head -n 1
fi
make --version | head -n 1

printf "\n${C_CYAN}[ok]${C_RST} Ready to build with Clang: ${C_WHT}make TOOLCHAIN=clang all${C_RST}\n\n"

if [ -x "${SCRIPT_DIR}/version.sh" ]; then
    "${SCRIPT_DIR}/version.sh"
fi
