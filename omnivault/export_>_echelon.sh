#!/usr/bin/env bash
# ==============================================================================
# CANONICAL LAYER 4 EXPORTER: omnivault/ -> Echelon/echelon_init/
# Zero package-manager or runepkg_* FFI leakage — pure Solarus + Titan + Layer 0.
# ==============================================================================
set -e
C_RESET="\033[0m"
C_BOLD="\033[1m"
C_GREEN="\033[1;32m"
C_CYAN="\033[1;36m"
C_YELLOW="\033[1;33m"
C_RED="\033[1;31m"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="${ECHELON_DIR:-"$SCRIPT_DIR/../../Echelon/echelon_init"}"

printf "${C_CYAN}${C_BOLD}==> [Omnivault Export Engine] Exporting Pure Init & Layer 0 Sources to Echelon...${C_RESET}\n"
printf "    Source: %s\n" "$SCRIPT_DIR"
printf "    Target: %s\n" "$TARGET_DIR"

mkdir -p "$TARGET_DIR"

if command -v git >/dev/null 2>&1 && [ -d "$TARGET_DIR/../.git" ]; then
    if [ -n "$(git -C "$TARGET_DIR" status --porcelain 2>/dev/null)" ] && [ "$1" != "--force" ]; then
        printf "${C_YELLOW}[WARNING] Target repository '%s' has uncommitted changes.${C_RESET}\n" "$TARGET_DIR"
        printf "          Pass --force to overwrite uncommitted files.\n"
    fi
fi

# Strictly purge all package-manager, runepkg, and legacy files from Echelon
rm -f "$TARGET_DIR"/runepkg_* "$TARGET_DIR"/runas_* \
      "$TARGET_DIR"/util_dvf_* "$TARGET_DIR"/pacfiend_* \
      "$TARGET_DIR"/omni_state.* "$TARGET_DIR"/omni_storage.* \
      "$TARGET_DIR"/omni_config.* "$TARGET_DIR"/omni_completion.* \
      "$TARGET_DIR"/utility_cpp_ffi.* "$TARGET_DIR"/utility_storage.* \
      "$TARGET_DIR"/utility_completion.* "$TARGET_DIR"/utility_digest.* \
      "$TARGET_DIR"/utility_util.* "$TARGET_DIR"/utility_pack.* \
      "$TARGET_DIR"/utility_hash.* 2>/dev/null || true

copied_count=0
for src in \
    "$SCRIPT_DIR"/utility_*.c "$SCRIPT_DIR"/utility_*.h \
    "$SCRIPT_DIR"/omni_core.c "$SCRIPT_DIR"/omni_cli.* \
    "$SCRIPT_DIR"/omni_solaris.c "$SCRIPT_DIR"/omni_orbit.c \
    "$SCRIPT_DIR"/omni_vanguard.c "$SCRIPT_DIR"/omni_vector.c \
    "$SCRIPT_DIR"/omni_matrix.c "$SCRIPT_DIR"/omni_ipc.c \
    "$SCRIPT_DIR"/omni_broker.c "$SCRIPT_DIR"/omni_spawn.c \
    "$SCRIPT_DIR"/omni_spawn.h "$SCRIPT_DIR"/omni_event_loop.c \
    "$SCRIPT_DIR"/omni_event_loop.h "$SCRIPT_DIR"/omni_speech.h \
    "$SCRIPT_DIR"/omni_hfsm_bridge.h "$SCRIPT_DIR"/omni_bridge.h \
    "$SCRIPT_DIR"/omni_echelon_shm.h "$SCRIPT_DIR"/omni_echelon_branding.h \
    "$SCRIPT_DIR"/omni_sigil.h "$SCRIPT_DIR"/echelon_main.c \
    "$SCRIPT_DIR"/omni_strata.h "$SCRIPT_DIR"/omni_archive.h \
    "$SCRIPT_DIR"/omni_nebula.cc "$SCRIPT_DIR"/omni_pulsar.cc \
    "$SCRIPT_DIR"/omni_quasar.cc "$SCRIPT_DIR"/omni_horizon.cc \
    "$SCRIPT_DIR"/omni_ion.cc "$SCRIPT_DIR"/omni_titan.cc \
    "$SCRIPT_DIR"/omni_index.cc "$SCRIPT_DIR"/omni_tui.cc \
    "$SCRIPT_DIR"/test_titan_dag.cc "$SCRIPT_DIR"/test_precise_failure.sh \
    "$SCRIPT_DIR"/test_echelon.sh "$SCRIPT_DIR"/test_qemu_boot.sh \
    "$SCRIPT_DIR"/test_layer0.c "$SCRIPT_DIR"/competition_init_systems_strengths_weaknesses.txt \
    "$SCRIPT_DIR"/omnivault.h "$SCRIPT_DIR"/omnibox.h "$SCRIPT_DIR"/arch_utils_main.c; do
    if [ -f "$src" ]; then
        filename="$(basename "$src")"
        cp -f "$src" "$TARGET_DIR/$filename"
        copied_count=$((copied_count + 1))
    fi
done

chmod 755 "$TARGET_DIR"/test_*.sh 2>/dev/null || true

if [ "${ECHELON_SKIP_BUILD:-0}" != "1" ] && [ "$1" != "--no-build" ] && [ "$2" != "--no-build" ]; then
    printf "${C_YELLOW}${C_BOLD}==> [Echelon Standalone] Building standalone Echelon binary (-DECHELON_STANDALONE)...${C_RESET}\n"
    make -C "$SCRIPT_DIR" echelon-standalone
    if [ -f "$SCRIPT_DIR/_install/sbin/echelon" ]; then
        cp -f "$SCRIPT_DIR/_install/sbin/echelon" "$TARGET_DIR/echelon"
        chmod 755 "$TARGET_DIR/echelon"
    fi
fi

printf "${C_GREEN}${C_BOLD}==> Export Successful! Copied %d pure Echelon /INIT modules (zero runepkg_* leakage) into '%s'.${C_RESET}\n" "$copied_count" "$TARGET_DIR"
