#!/usr/bin/env bash
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${RUNEPKG_DIR:-"$SCRIPT_DIR/../../runepkg/runepkg"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting RunePKG, Utility & Omni State Sources...${C_RESET}\n"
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

# Clean obsolete utility_* state/storage/config/completion files from target
rm -f "$TARGET_DIR"/utility_state.* "$TARGET_DIR"/utility_storage.* "$TARGET_DIR"/utility_config.* "$TARGET_DIR"/utility_completion.* "$TARGET_DIR"/utility_digest.* "$TARGET_DIR"/runepkg_util.* "$TARGET_DIR"/runepkg_pack.* "$TARGET_DIR"/utility_hashtable.* 2>/dev/null || true

copied_count=0
for src in "$SCRIPT_DIR"/runepkg_*.c "$SCRIPT_DIR"/runepkg_*.h "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h "$SCRIPT_DIR"/omni_state.* "$SCRIPT_DIR"/omni_storage.* "$SCRIPT_DIR"/omni_config.* "$SCRIPT_DIR"/omni_completion.* "$SCRIPT_DIR"/omni_bridge.h "$SCRIPT_DIR"/omni_beacon.c "$SCRIPT_DIR"/omni_http_fsm.c "$SCRIPT_DIR"/omni_stream.c "$SCRIPT_DIR"/omni_horizon.cc; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        case "$filename" in
            utility_state.*|utility_storage.*|utility_config.*|utility_completion.*)
                continue
                ;;
        esac
        cp -f "$src" "$TARGET_DIR/$filename"
        copied_count=$((copied_count + 1))
    fi
done

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d RunePKG, Utility & Omni State C89 modules into '%s'.${C_RESET}\n" "$copied_count" "$TARGET_DIR"
