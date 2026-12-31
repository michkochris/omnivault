#!/usr/bin/env bash
# ==============================================================================
# CANONICAL LAYER 4 EXPORTER: omnivault/omnivault -> ../../echelon/echelon
# Zero package-manager leakage — pure Solarus + Titan + Layer 0 + Makefile.echelon
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${ECHELON_DIR:-"$SCRIPT_DIR/../../echelon/echelon"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Pure Init & Layer 0 Sources to Echelon...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

mkdir -p "$TARGET_DIR" "$TARGET_DIR/ztestsuite"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# Strictly purge package-manager leaks, legacy root tests, and stray compiled binaries from target root
rm -f "$TARGET_DIR"/runepkg_* "$TARGET_DIR"/runas_* \
      "$TARGET_DIR"/util_dvf_* "$TARGET_DIR"/pacfiend_* "$TARGET_DIR"/crackpkg* \
      "$TARGET_DIR"/omni_state.* "$TARGET_DIR"/omni_storage.* \
      "$TARGET_DIR"/omni_config.* "$TARGET_DIR"/omni_completion.* \
      "$TARGET_DIR"/utility_cpp_ffi.* "$TARGET_DIR"/utility_storage.* \
      "$TARGET_DIR"/utility_completion.* "$TARGET_DIR"/utility_digest.* \
      "$TARGET_DIR"/utility_util.* "$TARGET_DIR"/utility_pack.* \
      "$TARGET_DIR"/utility_hash.* \
      "$TARGET_DIR"/test_*.c "$TARGET_DIR"/test_*.cc "$TARGET_DIR"/test_*.sh \
      "$TARGET_DIR"/echelon "$TARGET_DIR"/echelond "$TARGET_DIR"/echctl \
      "$TARGET_DIR"/init "$TARGET_DIR"/service "$TARGET_DIR"/*.exe 2>/dev/null || true

copied_count=0
for src in \
    "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h \
    "$SCRIPT_DIR"/omnivault_core.c "$SCRIPT_DIR"/omni_cli.* \
    "$SCRIPT_DIR"/omnivault_solaris.c "$SCRIPT_DIR"/omnivault_orbit.c \
    "$SCRIPT_DIR"/omnivault_vanguard.c "$SCRIPT_DIR"/omnivault_vector.c \
    "$SCRIPT_DIR"/omnivault_matrix.c "$SCRIPT_DIR"/omnivault_ipc.c \
    "$SCRIPT_DIR"/omnivault_broker.c "$SCRIPT_DIR"/omnivault_spawn.c \
    "$SCRIPT_DIR"/omnivault_spawn.h "$SCRIPT_DIR"/omnivault_event_loop.c \
    "$SCRIPT_DIR"/omnivault_event_loop.h "$SCRIPT_DIR"/omnivault_speech.h \
    "$SCRIPT_DIR"/omnivault_hfsm_bridge.h "$SCRIPT_DIR"/omnivault_bridge.h \
    "$SCRIPT_DIR"/omnivault_echelon_shm.h "$SCRIPT_DIR"/omnivault_echelon_branding.h \
    "$SCRIPT_DIR"/omnivault_sigil.h "$SCRIPT_DIR"/echelon_main.c \
    "$SCRIPT_DIR"/omnivault_strata.h "$SCRIPT_DIR"/omnivault_archive.h \
    "$SCRIPT_DIR"/omnivault_nebula.cc "$SCRIPT_DIR"/omnivault_pulsar.cc \
    "$SCRIPT_DIR"/omnivault_quasar.cc "$SCRIPT_DIR"/omnivault_horizon.cc \
    "$SCRIPT_DIR"/omnivault_ion.cc "$SCRIPT_DIR"/omnivault_titan.cc \
    "$SCRIPT_DIR"/omnivault_index.cc "$SCRIPT_DIR"/omnivault_tui.cc \
    "$SCRIPT_DIR"/omnivault.h "$SCRIPT_DIR"/omnibox.h "$SCRIPT_DIR"/arch_utils_main.c; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        copied_count=$((copied_count + 1))
    fi
done

for src in \
    "$SCRIPT_DIR"/ztestsuite/test_titan_dag.cc \
    "$SCRIPT_DIR"/ztestsuite/test_precise_failure.sh \
    "$SCRIPT_DIR"/ztestsuite/test_echelon.sh \
    "$SCRIPT_DIR"/ztestsuite/test_qemu_boot.sh \
    "$SCRIPT_DIR"/ztestsuite/test_layer0.c; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/ztestsuite/$filename"
        copied_count=$((copied_count + 1))
    fi
done

chmod 755 "$TARGET_DIR"/ztestsuite/test_*.sh 2>/dev/null || true

# Export flat plug-in Makefile.echelon and downstream main Makefile
cp -f "$SCRIPT_DIR/Makefile.echelon" "$TARGET_DIR/Makefile.echelon"
cat << 'EOF' > "$TARGET_DIR/Makefile"
include Makefile.echelon
EOF

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d pure Echelon /INIT modules + Makefile.echelon into '%s'.${C_RESET}\n" "$copied_count" "$TARGET_DIR"
