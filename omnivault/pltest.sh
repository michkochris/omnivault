for f in $(find lib/perlz -name '*.pl' | sort); do
  if ./_install/bin/perlz --parse-only "$f" >/dev/null 2>&1; then
    printf "PASS %s\n" "$f"
  else
    printf "FAIL %s: " "$f"
    ./_install/bin/perlz --parse-only "$f" 2>&1 | head -n 1
  fi
done | ./_install/bin/a-de-regt stream
