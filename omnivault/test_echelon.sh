#!/bin/bash
set -e

# Pre-clean stale sockets and leftover test processes from prior runs
sudo rm -f /run/echelon/titan.sock /run/omnivault/speech.sock
sudo pkill -9 -x sleep 2>/dev/null || true

# Setup Echelon directories
sudo mkdir -p /etc/echelon/services
sudo mkdir -p /run/echelon

# Create test services
cat << 'EOF' | sudo tee /etc/echelon/services/oneshot_test.svc
name=oneshot_test
type=oneshot
exec=/bin/echo "Oneshot is complete"
EOF

cat << 'EOF' | sudo tee /etc/echelon/services/longrun_test.svc
name=longrun_test
type=longrun
exec=/bin/sleep 1000
after=oneshot_test
EOF

echo "==> Starting Tier 1 solaris in background..."
sudo ./_install/bin/omnivault init &
SOLARIS_PID=$!

# Wait for socket
sleep 2

echo "==> Checking socket..."
sudo ls -la /run/echelon/titan.sock

echo "==> Service List:"
sudo ./_install/bin/omnivault service list

echo "==> Service Status (oneshot):"
sudo ./_install/bin/omnivault service status oneshot_test

echo "==> Service Status (longrun):"
sudo ./_install/bin/omnivault service status longrun_test

echo "==> Shutting down Tier 1 via SIGTERM..."
sudo kill -TERM $SOLARIS_PID

sleep 2

echo "==> Check if socket was cleaned up:"
if [ ! -e /run/echelon/titan.sock ]; then
    echo "✅ Socket successfully cleaned up!"
else
    echo "❌ Socket still exists :("
    sudo rm -f /run/echelon/titan.sock
fi

# Clean up test service files & child processes
sudo pkill -9 -x sleep 2>/dev/null || true
sudo rm -f /etc/echelon/services/oneshot_test.svc
sudo rm -f /etc/echelon/services/longrun_test.svc
