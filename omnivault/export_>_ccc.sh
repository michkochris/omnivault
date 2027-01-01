#!/usr/bin/env bash
# ==============================================================================
# CANONICAL CCC EXPORTER: omnivault/omnivault -> ../../ccc/ccc
# Exports Layer 0 ANSI C89 Arch-Utils + CCC modules + playground guide + Makefile.ccc
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${CCC_DIR:-"$SCRIPT_DIR/../../ccc/ccc"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Layer 0 Arch-Utils & CCC Playground...${C_RESET}\n"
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
rm -f "$TARGET_DIR"/arch-utils "$TARGET_DIR"/ccc "$TARGET_DIR"/libarchutils.a \
      "$TARGET_DIR"/libarchutils.so "$TARGET_DIR"/*.exe 2>/dev/null || true

l0_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h \
           "$SCRIPT_DIR"/arch_utils_main.c \
           "$SCRIPT_DIR"/omnivault_m4.c "$SCRIPT_DIR"/omnivault_m4.h \
           "$SCRIPT_DIR"/perlz_xs_interface.h "$SCRIPT_DIR"/luaz_stack_interface.h \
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

ccc_count=0
for src in "$SCRIPT_DIR"/compiler_*.c "$SCRIPT_DIR"/compiler_*.h "$SCRIPT_DIR"/ccc_*.c "$SCRIPT_DIR"/ccc_*.h \
           "$SCRIPT_DIR"/ccc_*.cc "$SCRIPT_DIR"/ccc_*.hpp \
           "$SCRIPT_DIR"/arch_utils_ccc_playground.txt; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        ccc_count=$((ccc_count + 1))
    fi
done

for src in "$SCRIPT_DIR"/ztestsuite/test_layer0.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase1_gen2.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase2_gen2.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase3_gen2.c \
           "$SCRIPT_DIR"/ztestsuite/test_ccc.sh \
           "$SCRIPT_DIR"/ztestsuite/massive_test.h \
           "$SCRIPT_DIR"/ztestsuite/massive_test.c \
           "$SCRIPT_DIR"/ztestsuite/massive_test.cc \
           "$SCRIPT_DIR"/ztestsuite/massive_test.java \
           "$SCRIPT_DIR"/ztestsuite/massive_test.f90 \
           "$SCRIPT_DIR"/ztestsuite/massive_test.go \
           "$SCRIPT_DIR"/ztestsuite/massive_test.rs \
           "$SCRIPT_DIR"/ztestsuite/massive_test.zig \
           "$SCRIPT_DIR"/ztestsuite/massive_test.adb \
           "$SCRIPT_DIR"/ztestsuite/massive_test.cob "$SCRIPT_DIR"/ztestsuite/massive_test.xs \
           "$SCRIPT_DIR"/ztestsuite/test_ccc_glue.c \
           "$SCRIPT_DIR"/ztestsuite/test_cmd_dispatch.c; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/ztestsuite/$filename"
    fi
done
chmod 755 "$TARGET_DIR"/ztestsuite/*.sh 2>/dev/null || true

# Export flat plug-in Makefile.ccc, README, and downstream main Makefile
if [ -f "$SCRIPT_DIR/CCC_README.md" ]; then
    cp -f "$SCRIPT_DIR/CCC_README.md" "$TARGET_DIR/../README.md"
fi
cp -f "$SCRIPT_DIR/Makefile.ccc" "$TARGET_DIR/Makefile.ccc"
cat << 'EOF' > "$TARGET_DIR/Makefile"
include Makefile.ccc
EOF

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d Layer 0 modules, %d CCC files + Makefile.ccc into '%s'.${C_RESET}\n" \
    "$l0_count" "$ccc_count" "$TARGET_DIR"
