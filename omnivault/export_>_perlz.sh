#!/usr/bin/env bash
# ==============================================================================
# CANONICAL PERLZ EXPORTER: omnivault/omnivault -> ../../perlz/perlz
# Exports Layer 0 ANSI C89 Arch-Utils + perlz modules + CPERLZ_README.md + Makefile.perlz
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${PERLZ_DIR:-"$SCRIPT_DIR/../../perlz/perlz"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Layer 0 Arch-Utils & perlz Foundation...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

mkdir -p "$TARGET_DIR" "$TARGET_DIR/ztestsuite" "$TARGET_DIR/examples"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# Purge any stray root binaries or build artifacts before export
rm -f "$TARGET_DIR"/perlz "$TARGET_DIR"/libarchutils.a \
      "$TARGET_DIR"/libarchutils.so "$TARGET_DIR"/*.exe 2>/dev/null || true

l0_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h \
           "$SCRIPT_DIR"/arch-utils-config "$SCRIPT_DIR"/omnivault.h; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        case "$filename" in
            utility_cdef_direct_call.c|utility_cdef_direct_call.h)
                continue ;;
        esac
        cp -f "$src" "$TARGET_DIR/$filename"
        l0_count=$((l0_count + 1))
    fi
done

pz_count=0
for src in "$SCRIPT_DIR"/perlz_*.c "$SCRIPT_DIR"/perlz_*.h \
           "$SCRIPT_DIR"/perlz_*.cc "$SCRIPT_DIR"/perlz_*.hpp \
           "$SCRIPT_DIR"/perlz.hpp; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        pz_count=$((pz_count + 1))
    fi
done

for src in "$SCRIPT_DIR"/examples/embed_c.c "$SCRIPT_DIR"/examples/embed_cc.cc; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/examples/$filename"
    fi
done

for src in "$SCRIPT_DIR"/ztestsuite/test_layer0.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase1_gen2.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase2_gen2.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase3_gen2.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase4a_gen2.c \
           "$SCRIPT_DIR"/ztestsuite/test_perlz.c \
           "$SCRIPT_DIR"/ztestsuite/test_cdef_extbuild.c \
           "$SCRIPT_DIR"/ztestsuite/test_perlz_rescue.c \
           "$SCRIPT_DIR"/ztestsuite/test_perlz_full.c; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/ztestsuite/$filename"
    fi
done

for src in "$SCRIPT_DIR"/a-de-regt_color.h "$SCRIPT_DIR"/a-de-regt_color.c \
           "$SCRIPT_DIR"/a-de-regt_diag.h "$SCRIPT_DIR"/a-de-regt_diag.c; do
    if [ -f "$src" ]; then
        cp -f "$src" "$TARGET_DIR/$(basename "$src")"
    fi
done

if [ -d "$SCRIPT_DIR/ztestsuite/perlz" ]; then
    mkdir -p "$TARGET_DIR/ztestsuite/perlz"
    cp -Rf "$SCRIPT_DIR/ztestsuite/perlz/." "$TARGET_DIR/ztestsuite/perlz/"
fi

if [ -d "$SCRIPT_DIR/lib/perlz" ]; then
    mkdir -p "$TARGET_DIR/lib/perlz"
    cp -Rf "$SCRIPT_DIR/lib/perlz/." "$TARGET_DIR/lib/perlz/"
fi

# Export flat plug-in Makefile.perlz, README, and downstream main Makefile
if [ -f "$SCRIPT_DIR/CPERLZ_README.md" ]; then
    cp -f "$SCRIPT_DIR/CPERLZ_README.md" "$TARGET_DIR/../README.md"
fi
cp -f "$SCRIPT_DIR/Makefile.perlz" "$TARGET_DIR/Makefile.perlz"
cat << 'EOF' > "$TARGET_DIR/Makefile"
include Makefile.perlz
EOF

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d Layer 0 modules, %d perlz files + Makefile.perlz into '%s'.${C_RESET}\n" \
    "$l0_count" "$pz_count" "$TARGET_DIR"
