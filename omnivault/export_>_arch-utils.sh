#!/usr/bin/env bash
# ==============================================================================
# CANONICAL LAYER 0 EXPORTER: omnivault/omnivault -> ../../arch-utils/arch-utils
# Exports pure ANSI C89 Layer 0 modules + unified plug-in Makefile.arch-utils
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${ARCH_UTILS_DIR:-"$SCRIPT_DIR/../../arch-utils/arch-utils"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Layer 0 ANSI C89 Arch-Utils Sources...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

mkdir -p "$TARGET_DIR" "$TARGET_DIR/ztestsuite"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# Purge any stray root binaries, legacy root test files, or build artifacts before export
rm -f "$TARGET_DIR"/arch-utils "$TARGET_DIR"/test_layer0 "$TARGET_DIR"/test_phase1_gen2 "$TARGET_DIR"/test_phase2_gen2 "$TARGET_DIR"/test_phase3_gen2 "$TARGET_DIR"/test_phase4a_gen2 "$TARGET_DIR"/test_phase4b_gen2 "$TARGET_DIR"/test_utility_resolver "$TARGET_DIR"/test_layer0_lockdown "$TARGET_DIR"/test_utility_psychic "$TARGET_DIR"/test_tls13_hybrid "$TARGET_DIR"/test_rpm_v6 "$TARGET_DIR"/test_layer0_security "$TARGET_DIR"/test_pkg_vercmp_ux \
      "$TARGET_DIR"/test_*.c "$TARGET_DIR"/test_*.sh \
      "$TARGET_DIR"/libarchutils.a "$TARGET_DIR"/libarchutils.so "$TARGET_DIR"/*.exe 2>/dev/null || true

copied_count=0
for src in "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h \
           "$SCRIPT_DIR"/arch_utils_main.c "$SCRIPT_DIR"/aderegt_main.c \
           "$SCRIPT_DIR"/compiler_frontend.c "$SCRIPT_DIR"/compiler_frontend.h "$SCRIPT_DIR"/compiler_ccc_xs.c "$SCRIPT_DIR"/compiler_ccc_xs.h \
           "$SCRIPT_DIR"/omnivault_m4.c "$SCRIPT_DIR"/omnivault_m4.h \
           "$SCRIPT_DIR"/perlz_*.c "$SCRIPT_DIR"/perlz_*.h \
           "$SCRIPT_DIR"/arch-utils-config "$SCRIPT_DIR"/omnivault.h; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        case "$filename" in
            utility_cdef_direct_call.c|utility_cdef_direct_call.h|perlz_dynaloader_posix.c|perlz_dynaloader_posix.h|perlz_entry_*.c)
                continue ;;
        esac
        cp -f "$src" "$TARGET_DIR/$filename"
        copied_count=$((copied_count + 1))
    fi
done

for src in "$SCRIPT_DIR"/ztestsuite/test_layer0.c \
           "$SCRIPT_DIR"/ztestsuite/test_phase1_gen2.c "$SCRIPT_DIR"/ztestsuite/test_phase1_gen2_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_phase2_gen2.c "$SCRIPT_DIR"/ztestsuite/test_phase2_gen2_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_phase3_gen2.c "$SCRIPT_DIR"/ztestsuite/test_phase3_gen2_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_phase4a_gen2.c "$SCRIPT_DIR"/ztestsuite/test_phase4a_gen2_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_phase4b_gen2.c "$SCRIPT_DIR"/ztestsuite/test_phase4b_gen2_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_tls13_hybrid.c "$SCRIPT_DIR"/ztestsuite/test_tls13_hybrid_live.sh \
           "$SCRIPT_DIR"/ztestsuite/test_rpm_v6.c "$SCRIPT_DIR"/ztestsuite/test_hybrid_rpm_suite.sh \
           "$SCRIPT_DIR"/ztestsuite/test_layer0_security.c "$SCRIPT_DIR"/ztestsuite/test_layer0_security_audit.sh \
           "$SCRIPT_DIR"/ztestsuite/test_pkg_vercmp_ux.c "$SCRIPT_DIR"/ztestsuite/test_pkg_batch_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_utility_resolver.c "$SCRIPT_DIR"/ztestsuite/test_utility_resolver_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_layer0_lockdown.c "$SCRIPT_DIR"/ztestsuite/test_layer0_lockdown_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_utility_psychic.c "$SCRIPT_DIR"/ztestsuite/test_utility_psychic_proof.sh \
           "$SCRIPT_DIR"/ztestsuite/test_ccc.sh \
           "$SCRIPT_DIR"/ztestsuite/massive_test.h "$SCRIPT_DIR"/ztestsuite/massive_test.c \
           "$SCRIPT_DIR"/ztestsuite/massive_test.cc "$SCRIPT_DIR"/ztestsuite/massive_test.java \
           "$SCRIPT_DIR"/ztestsuite/massive_test.f90 "$SCRIPT_DIR"/ztestsuite/massive_test.go \
           "$SCRIPT_DIR"/ztestsuite/massive_test.rs "$SCRIPT_DIR"/ztestsuite/massive_test.zig \
           "$SCRIPT_DIR"/ztestsuite/massive_test.adb "$SCRIPT_DIR"/ztestsuite/massive_test.cob "$SCRIPT_DIR"/ztestsuite/massive_test.xs \
           "$SCRIPT_DIR"/ztestsuite/test_omni_m4.c \
           "$SCRIPT_DIR"/ztestsuite/test_utility_compiler_plumbing.c \
           "$SCRIPT_DIR"/ztestsuite/test_aderegt_lens.c; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/ztestsuite/$filename"
        copied_count=$((copied_count + 1))
    fi
done
chmod 755 "$TARGET_DIR"/ztestsuite/*.sh 2>/dev/null || true

# Export flat plug-in Makefile.arch-utils, README, and downstream main Makefile
if [ -f "$SCRIPT_DIR/CARCH_UTILS_README.md" ]; then
    cp -f "$SCRIPT_DIR/CARCH_UTILS_README.md" "$TARGET_DIR/../README.md"
fi
cp -f "$SCRIPT_DIR/Makefile.arch-utils" "$TARGET_DIR/Makefile.arch-utils"
cat << 'EOF' > "$TARGET_DIR/Makefile"
include Makefile.arch-utils
EOF

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d Layer 0 modules + Makefile.arch-utils into '%s'.${C_RESET}\n" "$copied_count" "$TARGET_DIR"
