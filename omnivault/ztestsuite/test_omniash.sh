#!/bin/bash
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

echo 'Test 1: Variable expansion'
./_install/bin/omniash -c "echo '\$HOME' \"\$HOME\""

echo 'Test 2a: false | true'
./_install/bin/omniash -c "false | true"
echo "exit_code=$?"

echo 'Test 2b: true | false'
./_install/bin/omniash -c "true | false"
echo "exit_code=$?"

echo 'Test 3: Exit code'
./_install/bin/omniash -c "exit 42"
echo "exit_code=$?"
