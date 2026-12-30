#!/usr/bin/env bash
# ==============================================================================
# OMNIVAULT MULTI-REPO SYNC & BUILD PIPELINE
# Exports all 5 downstream repos using relative ../../<repo>/<repo> paths
# and builds each cleanly into its dedicated _install/ directory (zero symlinks).
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"

ARCH_UTILS_TARGET="${ARCH_UTILS_DIR:-"$BASE_DIR/arch-utils/arch-utils"}"
ECHELON_TARGET="${ECHELON_DIR:-"$BASE_DIR/echelon/echelon"}"
PACFIEND_TARGET="${PACFIEND_DIR:-"$BASE_DIR/pacfiend/pacfiend"}"
RUNEPKG_TARGET="${RUNEPKG_DIR:-"$BASE_DIR/runepkg/runepkg"}"
UTIL_DVF_TARGET="${UTIL_DVF_DIR:-"$BASE_DIR/util_dvf/util_dvf"}"

cd "$SCRIPT_DIR"

echo "==> [1/6] Running all 5 plug-in export scripts from Omnivault..."
bash './export_>_arch-utils.sh' --force
bash './export_>_echelon.sh' --force
bash './export_>_pacfiend.sh' --force
bash './export_>_runepkg.sh' --force
bash './export_>_util_dvf.sh' --force

echo "==> [2/6] Building & verifying arch-utils ($ARCH_UTILS_TARGET)..."
cd "$ARCH_UTILS_TARGET"
make clean-all
make all audit-layer0 test-layer0 test-gen2-phase1 test-gen2-phase2 test-gen2-phase3 test-gen2-phase4a test-gen2-phase4b test-resolver test-layer0-lockdown test-psychic

echo "==> [3/6] Building & verifying echelon ($ECHELON_TARGET)..."
cd "$ECHELON_TARGET"
make clean-all
make all test-titan-dag

echo "==> [4/6] Building pacfiend ($PACFIEND_TARGET)..."
cd "$PACFIEND_TARGET"
make clean-all
make all

echo "==> [5/6] Building runepkg ($RUNEPKG_TARGET)..."
cd "$RUNEPKG_TARGET"
make clean-all
make all

echo "==> [6/6] Building util_dvf ($UTIL_DVF_TARGET)..."
cd "$UTIL_DVF_TARGET"
make clean-all
make all

echo "==> ALL REPOSITORIES SUCCESSFULLY SYNCHRONIZED, EXPORTED, AND STAGED IN _install/!"
