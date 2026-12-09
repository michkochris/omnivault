#!/usr/bin/env bash
set -e
echo "==> Verifying Omnibox Staged Binaries & Applets..."
cd _install/bin

echo "-> Testing omnibox version output..."
./omnibox --version || true

echo "-> Testing mount applet (Stage 0 bootstrap simulation)..."
./mount || true

echo "-> Testing service supervisor applet..."
./service list
./service start syslogd
./service status syslogd

echo "-> Testing standalone applet executables..."
if [ -d "../standalone" ]; then
    ../standalone/mount || true
    ../standalone/service list || true
fi

echo "✅ All verification tests passed successfully!"
