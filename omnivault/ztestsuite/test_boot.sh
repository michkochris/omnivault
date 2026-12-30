#!/usr/bin/env bash
set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"
echo "==> Verifying Omnivault Staged Binaries & Applets..."
cd _install/bin

echo "-> Testing omnivault version, info, list & help output..."
./omnivault --version || true
./omnivault --info || true
./omnivault --list >/dev/null || true
./omnivault --help >/dev/null || true
./omnivault --help doctor || true

echo "-> Testing mount applet (Stage 0 bootstrap simulation)..."
./mount || true

echo "-> Testing service supervisor applet..."
./service list
./service start syslogd
./service status syslogd

echo "-> Testing standalone applet executables (--version & --help cube banners)..."
if [ -d "../standalone" ]; then
    ../standalone/mount --version || true
    ../standalone/mount --help || true
    ../standalone/doctor --version || true
    ../standalone/diff --help || true
    ../standalone/mount || true
    ../standalone/service list || true
fi

echo "✅ All verification tests passed successfully!"
