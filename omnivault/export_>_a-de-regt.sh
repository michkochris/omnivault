#!/usr/bin/env bash
# ==============================================================================
# export_>_a-de-regt.sh — Repo #10 Standalone Exporter (a-de-regt)
# Exports ONLY a-de-regt_*.{h,c} + minimal arch-utils substrate (ZERO TLS,
# ZERO HTTP, ZERO tri-pkg, ZERO compression, ZERO *matter).
# ==============================================================================
set -euo pipefail

C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_WHITE="\033[1;97m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_ROOT="${ADEREGT_REPO_DIR:-"$SCRIPT_DIR/../../a-de-regt"}"
TARGET_DIR="$TARGET_ROOT/a-de-regt"

mkdir -p "$TARGET_DIR" "$TARGET_DIR/ztestsuite"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Standalone Repo #10 (a-de-regt)...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_ROOT/.git" ]; then
    if [ -n "$(git -C "$TARGET_ROOT" status --porcelain 2>/dev/null)" ] && [ "${1:-}" != "--force" ]; then
        printf "${C_CYAN}${C_BOLD}[NOTE]${C_RESET} ${C_WHITE}Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "       Pass --force to overwrite uncommitted files.\n"
    fi
fi

# 1. Co-equal Layer 0 a-de-regt engine sources & headers
count_adr=0
for src in "$SCRIPT_DIR"/a-de-regt_*.h "$SCRIPT_DIR"/a-de-regt_*.c; do
    [ -f "$src" ] || continue
    cp -f "$src" "$TARGET_DIR/$(basename "$src")"
    count_adr=$((count_adr + 1))
done

# 2. Minimal arch-utils metal-floor substrate ONLY
SUBSTRATE=(
    utility_portable.h
    utility_defensive.h
    utility_security.h utility_security.c
    utility_slice.h    utility_slice.c
    utility_arena.h    utility_arena.c
    utility_lexer.h    utility_lexer.c
    utility_regex.h    utility_regex.c
)
for f in "${SUBSTRATE[@]}"; do
    cp -f "$SCRIPT_DIR/$f" "$TARGET_DIR/$f"
done

# 3. Makefile & standalone dual-split test suite
cp -f "$SCRIPT_DIR/Makefile.a-de-regt" "$TARGET_DIR/Makefile"
cp -f "$SCRIPT_DIR/ztestsuite/test_aderegt_dual_split.c" "$TARGET_DIR/ztestsuite/test_aderegt_dual_split.c"

# 4. Mirror master CADEREGT_README.md -> top-level README.md
if [ -f "$SCRIPT_DIR/CADEREGT_README.md" ]; then
    cp -f "$SCRIPT_DIR/CADEREGT_README.md" "$TARGET_ROOT/README.md"
fi

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d a-de-regt files + %d minimal substrate files + Makefile into '%s'.${C_RESET}\n" \
    "$count_adr" "${#SUBSTRATE[@]}" "$TARGET_DIR"
