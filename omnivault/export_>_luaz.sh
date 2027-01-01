#!/usr/bin/env bash
# ==============================================================================
# CANONICAL LUAZ EXPORTER: omnivault/omnivault -> ../../luaz/luaz
# Exports Layer 0 ANSI C89 Arch-Utils + luaz VM modules + Makefile.luaz
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${LUAZ_DIR:-"$SCRIPT_DIR/../../luaz/luaz"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Layer 0 Arch-Utils & luaz Micro-Lua VM...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

mkdir -p "$TARGET_DIR" "$TARGET_DIR/ztestsuite"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# Purge any stray root binaries or build artifacts before export
rm -f "$TARGET_DIR"/luaz "$TARGET_DIR"/luaz-dynamic "$TARGET_DIR"/libluaz.a \
      "$TARGET_DIR"/libluaz.so "$TARGET_DIR"/libarchutils.a "$TARGET_DIR"/*.exe 2>/dev/null || true

l0_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h \
           "$SCRIPT_DIR"/arch-utils-config "$SCRIPT_DIR"/omnivault.h; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        l0_count=$((l0_count + 1))
    fi
done

lz_count=0
for src in "$SCRIPT_DIR"/luaz_*.c "$SCRIPT_DIR"/luaz_*.h \
           "$SCRIPT_DIR"/touchdown_luaz_playground.txt; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        lz_count=$((lz_count + 1))
    fi
done

for src in "$SCRIPT_DIR"/ztestsuite/test_luaz_runtime.c \
           "$SCRIPT_DIR"/ztestsuite/test_luaz_dynamic.c \
           "$SCRIPT_DIR"/ztestsuite/test_luaz_tsan.c; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/ztestsuite/$filename"
    fi
done

# Export flat plug-in Makefile.luaz, README mirror, and downstream main Makefile
if [ -f "$SCRIPT_DIR/CLUAZ_README.md" ]; then
    cp -f "$SCRIPT_DIR/CLUAZ_README.md" "$TARGET_DIR/../README.md"
fi
cp -f "$SCRIPT_DIR/Makefile.luaz" "$TARGET_DIR/Makefile.luaz"
cat << 'EOF' > "$TARGET_DIR/Makefile"
include Makefile.luaz
EOF

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d Layer 0 modules, %d luaz files + Makefile.luaz into '%s'.${C_RESET}\n" \
    "$l0_count" "$lz_count" "$TARGET_DIR"
