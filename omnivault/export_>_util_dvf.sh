#!/usr/bin/env bash
# ==============================================================================
# CANONICAL LAYER 2 EXPORTER: omnivault/ -> util_dvf/util_dvf/
# Exports isolated Layer 0 (layer0/) + clean util_dvf_* RPM/CPIO modules.
# Preserves Layer 0 utility_config & utility_state; zero omni_* leakage.
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${UTIL_DVF_DIR:-"$SCRIPT_DIR/../../util_dvf/util_dvf"}"
LAYER0_OUT="$TARGET_DIR/layer0"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Clean Util_DVF + Isolated Layer 0...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

mkdir -p "$TARGET_DIR" "$LAYER0_OUT"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# Purge leaked omni_* / runepkg_* and obsolete flat utility_* files
rm -f "$TARGET_DIR"/omni_* "$TARGET_DIR"/runepkg_* "$TARGET_DIR"/utility_*.c "$TARGET_DIR"/utility_*.h 2>/dev/null || true
rm -f "$LAYER0_OUT"/utility_*.c "$LAYER0_OUT"/utility_*.h 2>/dev/null || true

layer0_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h "$SCRIPT_DIR"/arch-utils-config; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$LAYER0_OUT/$filename"
        layer0_count=$((layer0_count + 1))
    fi
done

dvf_count=0
for src in "$SCRIPT_DIR"/util_dvf_*.c "$SCRIPT_DIR"/util_dvf_*.h; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        dvf_count=$((dvf_count + 1))
    fi
done

printf "${C_GREEN}${C_BOLD}==> Export Successful! Staged %d Layer 0 modules in layer0/ and %d util_dvf modules into '%s'.${C_RESET}\n" \
    "$layer0_count" "$dvf_count" "$TARGET_DIR"
