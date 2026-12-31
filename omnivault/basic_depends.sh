#!/usr/bin/env bash
# ==============================================================================
# basic_depends.sh — Debian / Kali Linux Standard GCC Build Dependencies
# ==============================================================================
# Installs the standard GNU/Linux GCC/G++ build toolchain and core POSIX build
# utilities required for strict ANSI C89 / C++20 builds, then runs ./version.sh
# to verify the host environment (LFS-style).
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
    build-essential
    gcc
    g++
    make
    binutils
    libc6-dev
    file
    patch
    diffutils
    gawk
    m4
    tar
    gzip
    xz-utils
)

printf "${C_CYAN}==>${C_RST} ${C_WHT}Installing Debian/Kali standard GCC build dependencies...${C_RST}\n"
$SUDO apt-get update
$SUDO apt-get install -y --no-install-recommends "${PKGS[@]}"

printf "\n${C_GRN}[ok]${C_RST} ${C_WHT}Standard GCC dependencies installed.${C_RST}\n\n"

if [ -x "${SCRIPT_DIR}/version.sh" ]; then
    "${SCRIPT_DIR}/version.sh"
fi
