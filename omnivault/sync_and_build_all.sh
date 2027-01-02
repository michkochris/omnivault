#!/usr/bin/env bash
# ==============================================================================
# OMNIVAULT MULTI-REPO SYNC & BUILD PIPELINE
# Exports all 5 downstream repos using relative ../../<repo>/<repo> paths
# and builds each cleanly into its dedicated _install/ directory (zero symlinks).
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"

ADEREGT_TARGET="${ADEREGT_DIR:-"$BASE_DIR/a-de-regt/a-de-regt"}"
ARCH_UTILS_TARGET="${ARCH_UTILS_DIR:-"$BASE_DIR/arch-utils/arch-utils"}"
CCC_TARGET="${CCC_DIR:-"$BASE_DIR/ccc/ccc"}"
ECHELON_TARGET="${ECHELON_DIR:-"$BASE_DIR/echelon/echelon"}"
LUAZ_TARGET="${LUAZ_DIR:-"$BASE_DIR/luaz/luaz"}"
PACFIEND_TARGET="${PACFIEND_DIR:-"$BASE_DIR/pacfiend/pacfiend"}"
PERLZ_TARGET="${PERLZ_DIR:-"$BASE_DIR/perlz/perlz"}"
RUNEPKG_TARGET="${RUNEPKG_DIR:-"$BASE_DIR/runepkg/runepkg"}"
UTIL_DVF_TARGET="${UTIL_DVF_DIR:-"$BASE_DIR/util_dvf/util_dvf"}"

cd "$SCRIPT_DIR"

echo "==> [1/10] Running all 9 plug-in export scripts from Omnivault..."
bash './export_>_a-de-regt.sh' --force
bash './export_>_arch-utils.sh' --force
bash './export_>_ccc.sh' --force
bash './export_>_echelon.sh' --force
bash './export_>_luaz.sh' --force
bash './export_>_pacfiend.sh' --force
bash './export_>_perlz.sh' --force
bash './export_>_runepkg.sh' --force
bash './export_>_util_dvf.sh' --force

echo "==> [2/8] Building & verifying arch-utils ($ARCH_UTILS_TARGET)..."
cd "$ARCH_UTILS_TARGET"
rm -rf /tmp/au_l0_gate4_root
make clean-all
make -j4 all audit-layer0
make test-layer0 test-gen2-phase1 test-gen2-phase2 test-gen2-phase3 test-gen2-phase4a test-gen2-phase4b test-resolver test-layer0-lockdown test-psychic

echo "==> [3/8] Building & verifying ccc ($CCC_TARGET)..."
cd "$CCC_TARGET"
rm -rf /tmp/au_l0_gate4_root
make clean-all
make -j4 all audit-layer0
make test-lexer test-expr test-layer0 test-ccc

echo "==> [4/8] Building & verifying echelon ($ECHELON_TARGET)..."
cd "$ECHELON_TARGET"
make clean-all
make -j4 all test-titan-dag

echo "==> [5/8] Building pacfiend ($PACFIEND_TARGET)..."
cd "$PACFIEND_TARGET"
make clean-all
make -j4 all

echo "==> [6/8] Building & verifying perlz ($PERLZ_TARGET)..."
cd "$PERLZ_TARGET"
make clean-all
make -j4 all
make audit-layer0 test-lexer test-expr test-regex test-perlz
make test-perlz-musl
make -j4 all

echo "==> [7/8] Building runepkg ($RUNEPKG_TARGET)..."
cd "$RUNEPKG_TARGET"
make clean-all
make -j4 all

echo "==> [8/9] Building util_dvf ($UTIL_DVF_TARGET)..."
cd "$UTIL_DVF_TARGET"
make clean-all
make -j4 all

echo "==> [9/10] Building & verifying luaz ($LUAZ_TARGET)..."
cd "$LUAZ_TARGET"
make clean-all
make -j4 all
make audit-layer0 test-luaz test-luaz-tsan
make musl-all
make -j4 all

echo "==> [10/10] Building & verifying a-de-regt ($ADEREGT_TARGET)..."
cd "$ADEREGT_TARGET"
make clean-all
make -j4 all audit-aderegt test-aderegt-split
make musl-all
make -j4 all

echo "==> ALL 10 REPOSITORIES SUCCESSFULLY SYNCHRONIZED, EXPORTED, AND STAGED IN _install/!"
