#!/usr/bin/env bash
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${ARCH_UTILS_DIR:-"$SCRIPT_DIR/../../arch-utils/arch-utils"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting C89 Utility Matter & Rescue Sources to Arch-Utils...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

if [ ! -d "$TARGET_DIR" ]; then
    mkdir -p "$TARGET_DIR"
fi

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# Clean stateful DB files from target directory
rm -f "$TARGET_DIR"/runepkg_* "$TARGET_DIR"/utility_storage.* "$TARGET_DIR"/utility_config.* "$TARGET_DIR"/utility_state.* "$TARGET_DIR"/utility_completion.* "$TARGET_DIR"/utility_digest.* "$TARGET_DIR"/runepkg_util.* "$TARGET_DIR"/runepkg_pack.* "$TARGET_DIR"/utility_hashtable.* 2>/dev/null || true

copied_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        case "$filename" in
            utility_storage.*|utility_config.*|utility_state.*|utility_completion.*)
                continue
                ;;
        esac
        cp -f "$src" "$TARGET_DIR/$filename"
        copied_count=$((copied_count + 1))
    fi
done

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d Utility C89 matter & rescue modules into '%s'.${C_RESET}\n" "$copied_count" "$TARGET_DIR"
