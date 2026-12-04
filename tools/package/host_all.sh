#!/bin/bash
# Every Python host test of tools/package, in parallel, and the recorded image hashes. Linux or Mac, no Bazel. Run from the repository
# root. Prints the tests that did not pass and exits 1 if there are any.
set -u
jobs="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"
out="$(mktemp -d)"
export PYTHONPATH=tools/package:tools/package/test PYTHONDONTWRITEBYTECODE=1
ls tools/package/test/*_test.py | xargs -P "$jobs" -I{} sh -c \
  'n=$(basename {} .py); python3 -m unittest {} >"'"$out"'/$n.log" 2>&1 && echo "$n ok" || echo "$n FAILED"' | sort > "$out/summary.txt"
grep -c ' ok$' "$out/summary.txt" | sed 's/$/ tests passed/'
if grep -q FAILED "$out/summary.txt"; then
  grep FAILED "$out/summary.txt"
  echo "logs: $out"
  exit 1
fi
rm -rf "$out"
