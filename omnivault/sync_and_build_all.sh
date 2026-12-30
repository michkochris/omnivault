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
CCC_TARGET="${CCC_DIR:-"$BASE_DIR/ccc/ccc"}"
ECHELON_TARGET="${ECHELON_DIR:-"$BASE_DIR/echelon/echelon"}"
PACFIEND_TARGET="${PACFIEND_DIR:-"$BASE_DIR/pacfiend/pacfiend"}"
RUNEPKG_TARGET="${RUNEPKG_DIR:-"$BASE_DIR/runepkg/runepkg"}"
UTIL_DVF_TARGET="${UTIL_DVF_DIR:-"$BASE_DIR/util_dvf/util_dvf"}"

cd "$SCRIPT_DIR"

echo "==> [1/7] Running all 6 plug-in export scripts from Omnivault..."
bash './export_>_arch-utils.sh' --force
bash './export_>_ccc.sh' --force
bash './export_>_echelon.sh' --force
bash './export_>_pacfiend.sh' --force
bash './export_>_runepkg.sh' --force
bash './export_>_util_dvf.sh' --force

echo "==> [2/7] Building & verifying arch-utils ($ARCH_UTILS_TARGET)..."
cd "$ARCH_UTILS_TARGET"
make clean-all
make all audit-layer0 test-layer0 test-gen2-phase1 test-gen2-phase2 test-gen2-phase3 test-gen2-phase4a test-gen2-phase4b test-resolver test-layer0-lockdown test-psychic

echo "==> [3/7] Building & verifying ccc ($CCC_TARGET)..."
cd "$CCC_TARGET"
make clean-all
make all audit-layer0 test-lexer test-expr test-layer0

echo "==> [4/7] Building & verifying echelon ($ECHELON_TARGET)..."
cd "$ECHELON_TARGET"
make clean-all
make all test-titan-dag

echo "==> [5/7] Building pacfiend ($PACFIEND_TARGET)..."
cd "$PACFIEND_TARGET"
make clean-all
make all

echo "==> [6/7] Building runepkg ($RUNEPKG_TARGET)..."
cd "$RUNEPKG_TARGET"
make clean-all
make all

echo "==> [7/7] Building util_dvf ($UTIL_DVF_TARGET)..."
cd "$UTIL_DVF_TARGET"
make clean-all
make all

echo "==> ALL REPOSITORIES SUCCESSFULLY SYNCHRONIZED, EXPORTED, AND STAGED IN _install/!"
