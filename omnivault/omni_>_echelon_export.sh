#!/usr/bin/env bash
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${ECHELON_DIR:-"$SCRIPT_DIR/../../Echelon/echelon_init"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Pure Init & Matter Sources to Echelon...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

if [ ! -d "$TARGET_DIR" ]; then
    printf "${C_RED}[ERROR] Target directory '%s' does not exist! Aborting.${C_RESET}\n" "$TARGET_DIR" >&2
    exit 1
fi

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

copied_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h "$SCRIPT_DIR"/omni_*.c "$SCRIPT_DIR"/omni_*.h "$SCRIPT_DIR"/omni_*.cc "$SCRIPT_DIR"/omnivault.h "$SCRIPT_DIR"/omnibox.h; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        case "$filename" in
            runepkg_*|util_dvf_*)
                continue
                ;;
        esac
        cp -f "$src" "$TARGET_DIR/$filename"
        copied_count=$((copied_count + 1))
    fi
done

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d pure init C89/C++20 modules into '%s'.${C_RESET}\n" "$copied_count" "$TARGET_DIR"
