#!/usr/bin/env bash
set -e

OMNIVAULT_DIR="/home/michkochris/omnivault/omnivault"
cd "$OMNIVAULT_DIR"

echo "==> [1/6] Running all export scripts from Omnivault..."
./export_*arch-utils*.sh --force || ./export_*arch-utils*.sh
./export_*echelon*.sh --force || ./export_*echelon*.sh
./export_*pacfiend*.sh --force || ./export_*pacfiend*.sh
./export_*runepkg*.sh --force || ./export_*runepkg*.sh
./export_*util_dvf*.sh --force || ./export_*util_dvf*.sh

echo "==> [2/6] Building arch-utils..."
cd /home/michkochris/arch-utils/arch-utils
make clean-all || true
make all test-layer0

echo "==> [3/6] Building Echelon (echelon_init)..."
cd /home/michkochris/Echelon/echelon_init
make clean-all || true
make all

echo "==> [4/6] Building pacfiend..."
cd /home/michkochris/pacfiend/pacfiend
make clean-all || true
make all

echo "==> [5/6] Building runepkg..."
cd /home/michkochris/runepkg/runepkg
make clean-all || true
make all

echo "==> [6/6] Building util_dvf..."
cd /home/michkochris/util_dvf/util_dvf
make clean-all || true
make all

echo "==> ALL REPOSITORIES SUCCESSFULLY SYNCHRONIZED, EXPORTED, AND BUILT!"
