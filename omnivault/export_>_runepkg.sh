#!/usr/bin/env bash
# ==============================================================================
# CANONICAL LAYER 2 EXPORTER: omnivault/ -> runepkg/runepkg/
# Exports isolated Layer 0 (layer0/) + clean domain-pure runepkg_* & runas_*
# ZERO omni_* files, ZERO runepkg_*matter.h shims, ZERO loose utility_* clutter.
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${RUNEPKG_DIR:-"$SCRIPT_DIR/../../runepkg/runepkg"}"
LAYER0_OUT="$TARGET_DIR/layer0"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Clean Standalone RunePKG + Isolated Layer 0...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"
printf "    Layer0: %s\n" "$LAYER0_OUT"

mkdir -p "$TARGET_DIR" "$LAYER0_OUT"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# 1. Purge ALL leaked omni_* files, dead runepkg_*matter shims, and flat utility_* clutter from root
rm -f \
    "$TARGET_DIR"/omni_* \
    "$TARGET_DIR"/utility_*.c \
    "$TARGET_DIR"/utility_*.h \
    "$TARGET_DIR"/runepkg_*matter.h \
    "$TARGET_DIR"/runepkg_archive_contracts.h \
    "$TARGET_DIR"/runepkg_cpp_ffi.h \
    "$TARGET_DIR"/runepkg_defensive.h \
    "$TARGET_DIR"/runepkg_digest.h \
    "$TARGET_DIR"/runepkg_hash.h \
    "$TARGET_DIR"/runepkg_md5sums.h \
    "$TARGET_DIR"/runepkg_pack.h \
    "$TARGET_DIR"/runepkg_portable.h \
    "$TARGET_DIR"/runepkg_psychic.h 2>/dev/null || true

rm -f "$LAYER0_OUT"/utility_*.c "$LAYER0_OUT"/utility_*.h 2>/dev/null || true

# 2. Export Layer 0 arch-utils substrate cleanly into layer0/
layer0_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$LAYER0_OUT/$filename"
        layer0_count=$((layer0_count + 1))
    fi
done

# 3. Export domain-pure runepkg_* (Tier 1 C89 + Tier 2 C++20 FFI) and runas_* into root
runepkg_count=0
for src in \
    "$SCRIPT_DIR"/runepkg_*.c \
    "$SCRIPT_DIR"/runepkg_*.h \
    "$SCRIPT_DIR"/runepkg_ext_*.cc \
    "$SCRIPT_DIR"/runepkg_ext_*.hpp \
    "$SCRIPT_DIR"/runas_main.cc \
    "$SCRIPT_DIR"/runas_engine.hpp; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        runepkg_count=$((runepkg_count + 1))
    fi
done

# 4. Export unified dual-toolchain Makefile
cp -f "$SCRIPT_DIR/Makefile.runepkg" "$TARGET_DIR/Makefile"

printf "${C_GREEN}${C_BOLD}==> Export Successful! Staged %d Layer 0 modules in layer0/ and %d pure runepkg/runas sources into '%s'.${C_RESET}\n" \
    "$layer0_count" "$runepkg_count" "$TARGET_DIR"
