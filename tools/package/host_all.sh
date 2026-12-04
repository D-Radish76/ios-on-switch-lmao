#!/bin/bash
# Every Python host test of tools/package, in parallel. Run from the repository root, on Linux or on the Mac.
# A test that imports python.runfiles only works under Bazel: with bazel on PATH it runs there, otherwise it is listed as skipped.
# A test that needs the lz4 tool is skipped when lz4 is missing. Exit 1 if any test that ran did not pass.
set -u
jobs="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"
out="$(mktemp -d)"
export PYTHONPATH=tools/package:tools/package/test PYTHONDONTWRITEBYTECODE=1
plain=(); bazel_only=(); skipped=()
for f in tools/package/test/*_test.py; do
  name=$(basename "$f" .py)
  if grep -q "python.runfiles" "$f"; then
    bazel_only+=("$name")
  elif grep -q "lz4" "$f" && ! command -v lz4 >/dev/null; then
    skipped+=("$name (lz4 missing)")
  else
    plain+=("$f")
  fi
done
printf '%s\n' "${plain[@]}" | xargs -P "$jobs" -I{} sh -c \
  'n=$(basename {} .py); python3 -m unittest {} >"'"$out"'/$n.log" 2>&1 && echo "$n ok" || echo "$n FAILED"' | sort > "$out/summary.txt"
if [ "${#bazel_only[@]}" -gt 0 ]; then
  if command -v bazel >/dev/null; then
    targets=(); for n in "${bazel_only[@]}"; do targets+=("//tools/package/test:$n"); done
    bazel test --test_output=errors "${targets[@]}" >"$out/bazel.log" 2>&1 && echo "bazel: ${#targets[@]} runfiles tests ok" >> "$out/summary.txt" || echo "bazel runfiles tests FAILED" >> "$out/summary.txt"
  else
    for n in "${bazel_only[@]}"; do skipped+=("$n (needs bazel)"); done
  fi
fi
grep -c ' ok$' "$out/summary.txt" | sed 's/$/ passed/'
[ "${#skipped[@]}" -eq 0 ] || printf 'skipped: %s\n' "${skipped[@]}"
if grep -q FAILED "$out/summary.txt"; then
  grep FAILED "$out/summary.txt"
  echo "logs: $out"
  exit 1
fi
rm -rf "$out"
