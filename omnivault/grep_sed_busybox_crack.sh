#!/usr/bin/env bash
OUT="busybox_flags_spec.txt"
: > "$OUT"

# Skip applets that can reboot, wipe, lock up a root terminal, or wait on stdin
SKIP='^(init|linuxrc|reboot|poweroff|halt|nuke|clear|reset|resize|sh|ash|vi|ed|less|more|top|watch|getty|login|su|sulogin)$'

for app in $(busybox --list); do
    if [[ "$app" =~ $SKIP ]]; then
        echo "=== $app (SKIPPED) ===" >> "$OUT"
        continue
    fi

    echo "=== $app ===" >> "$OUT"
    timeout 1 busybox "$app" --help </dev/null 2>&1 \
        | sed -n '/^Usage:/,$p' >> "$OUT"
    echo "" >> "$OUT"
done

echo "Saved -> $OUT"
