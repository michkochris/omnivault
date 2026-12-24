#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"

cd "$SCRIPT_DIR"

echo "==> [1/6] Running all export scripts from Omnivault..."
./export_*arch-utils*.sh --force
./export_*echelon*.sh --force
./export_*pacfiend*.sh --force
./export_*runepkg*.sh --force
./export_*util_dvf*.sh --force

echo "==> [2/6] Building arch-utils..."
cd "$BASE_DIR/arch-utils/arch-utils"
make clean-all || true
make all test-layer0

echo "==> [3/6] Building Echelon (echelon_init)..."
cd "$BASE_DIR/Echelon/echelon_init"
make clean-all || true
make all

echo "==> [4/6] Building pacfiend..."
cd "$BASE_DIR/pacfiend/pacfiend"
make clean-all || true
make all

echo "==> [5/6] Building runepkg..."
cd "$BASE_DIR/runepkg/runepkg"
make clean-all || true
make all

echo "==> [6/6] Building util_dvf..."
cd "$BASE_DIR/util_dvf/util_dvf"
make clean-all || true
make all

echo "==> ALL REPOSITORIES SUCCESSFULLY SYNCHRONIZED, EXPORTED, AND BUILT!"
