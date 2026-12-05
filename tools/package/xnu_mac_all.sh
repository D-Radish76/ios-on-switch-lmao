#!/bin/bash
# The Mac side of the first XNU package in one run: the trace kernel and its check, the unseeded first-XNU package, the loader margin,
# the two builds that must fail, and the analysis-only board-gate queries. Run from the repository root. It never passes
# --//boot:erista_boot_run=true (no bootable Erista package is approved), never builds the seeded package (the seed is the owner's decision)
# and writes nothing to a card.
#
#     tools/package/xnu_mac_all.sh            (long: it builds the kernel)
set -u
status=0
step() { printf '\n== %s\n' "$1"; }
fail() { printf 'FAILED: %s\n' "$1"; status=1; }
flags=(--config=ios17 --//install:prebuilt=local)

step "kernel with the early trace, and its check (must pass)"
bazel build "${flags[@]}" --//kernel:early_trace=true //kernel:prelinked 2>&1 | tail -n 3
if [ "${PIPESTATUS[0]}" -eq 0 ]; then
  python3 tools/package/first_xnu_check.py kernel bazel-bin/kernel/kernel.macho || fail "first_xnu_check kernel"
else
  fail "trace kernel build"
fi

step "first XNU package (boot stays 0 in the board table)"
trace=(--//kernel:early_trace=true)
log=$(mktemp -t xnu_mac_all.XXXXXX)
if ! bazel build "${flags[@]}" "${trace[@]}" --output_groups=+loader //boot:erista_first_xnu >"$log" 2>&1; then
  fail "erista_first_xnu build (full log: $log)"
  tail -n 60 "$log"
else
  tail -n 3 "$log"
  # bazel-bin is not used: the output directory depends on the flags (a non-default flag can name it differently), so the paths come from
  # cquery under the same flags, the loader from its own output group, the package from the default outputs.
  resolve() { local p="$1"; [ -e "$p" ] || p="$(bazel info "${flags[@]}" execution_root 2>/dev/null)/$1"; printf '%s' "$p"; }
  loader_rel=""; package_rel=""
  if bazel cquery "${flags[@]}" "${trace[@]}" --output=files --output_groups=loader //boot:erista_first_xnu >"$log.o1" 2>"$log.q1"; then
    loader_rel=$(grep 'loader.uboot.bin$' "$log.o1" | tail -n 1)
  else
    fail "cquery of the loader output group (stderr: $log.q1)"; tail -n 20 "$log.q1"
  fi
  if bazel cquery "${flags[@]}" "${trace[@]}" --output=files //boot:erista_first_xnu >"$log.o2" 2>"$log.q2"; then
    package_rel=$(tail -n 1 "$log.o2")
  else
    fail "cquery of the package (stderr: $log.q2)"; tail -n 20 "$log.q2"
  fi
  if [ -n "$loader_rel" ] && [ -n "$package_rel" ]; then
    loader=$(resolve "$loader_rel"); package=$(resolve "$package_rel")
    echo "loader:  $loader"; echo "package: $package"
    if [ ! -f "$loader" ] || [ ! -f "$package/switchroot/ios/bl33.bin" ]; then
      fail "the first XNU loader or package file was not found at the cquery paths"
    else
      python3 tools/package/first_xnu_check.py margin "$loader" || fail "loader margin"
      python3 tools/package/first_xnu_check.py slot "$package/switchroot/ios/bl33.bin" --loader "$loader" || fail "the package's loader slot"
      shasum -a 256 "$loader" "$package"/switchroot/*/* 2>/dev/null
    fi
  else
    fail "the first XNU loader or package path was not given by cquery"
  fi
fi

step "builds that must fail (no trace kernel, release)"
if bazel build "${flags[@]}" //boot:erista_first_xnu >/dev/null 2>&1; then fail "built without early_trace"; else echo "refused, as required"; fi
if bazel build "${flags[@]}" --config=release //boot:erista_first_xnu >/dev/null 2>&1; then fail "built in release"; else echo "refused, as required"; fi

step "board gate, analysis only"
off=$(bazel aquery "${flags[@]}" --//kernel:early_trace=true 'mnemonic("BoardHeader|BoardAgree", //boot:erista_first_xnu)' 2>&1)
echo "$off" | grep -q "BoardHeader" && fail "gate off but a BoardHeader action exists" || echo "flag off: no BoardHeader action"
off17=$(bazel aquery "${flags[@]}" --//kernel:early_trace=true 'mnemonic("BoardHeader|BoardAgree", //boot:erista_ios17_boot)' 2>&1)
echo "$off17" | grep -q "BoardHeader" && fail "iOS 17 gate off but a BoardHeader action exists" || echo "iOS 17 flag off: no BoardHeader action"

step "tests"
bazel test --keep_going --test_output=errors "${flags[@]}" \
  //tools/package/test:boot_args_contract_test //tools/package/test:first_xnu_check_test //tools/package/test:erista_package_test \
  //tools/package/test:board_header_test //tools/package/test:boot_gate_rule_test //tools/package/test:boot_script_board_test \
  //boot/loader/test:carveout_gate_test //diagnostics/switch/test/... 2>&1 | tail -n 15
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "bazel test"

step "done"
[ "$status" -eq 0 ] && echo "ALL PASSED" || echo "SOMETHING FAILED"
exit "$status"
