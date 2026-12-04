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
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "trace kernel build"
python3 tools/package/first_xnu_check.py kernel bazel-bin/kernel/kernel.macho || fail "first_xnu_check kernel"

step "first XNU package (boot stays 0 in the board table)"
bazel build "${flags[@]}" --//kernel:early_trace=true //boot:erista_first_xnu 2>&1 | tail -n 3
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "erista_first_xnu build"
python3 tools/package/first_xnu_check.py margin bazel-bin/boot/erista_first_xnu_work/loader.uboot.bin || fail "loader margin"
shasum -a 256 bazel-bin/boot/erista-first-xnu/switchroot/*/* 2>/dev/null

step "builds that must fail (no trace kernel, release)"
if bazel build "${flags[@]}" //boot:erista_first_xnu >/dev/null 2>&1; then fail "built without early_trace"; else echo "refused, as required"; fi
if bazel build "${flags[@]}" --config=release //boot:erista_first_xnu >/dev/null 2>&1; then fail "built in release"; else echo "refused, as required"; fi

step "board gate, analysis only"
off=$(bazel aquery "${flags[@]}" --//kernel:early_trace=true 'mnemonic("BoardHeader|BoardAgree", //boot:erista_first_xnu)' 2>&1)
echo "$off" | grep -q "BoardHeader" && fail "gate off but a BoardHeader action exists" || echo "flag off: no BoardHeader action"

step "tests"
bazel test --keep_going --test_output=errors "${flags[@]}" \
  //tools/package/test:boot_args_contract_test //tools/package/test:first_xnu_check_test //tools/package/test:erista_package_test \
  //tools/package/test:board_header_test //tools/package/test:boot_gate_rule_test //tools/package/test:boot_script_board_test \
  //boot/loader/test:carveout_gate_test //diagnostics/switch/test/... 2>&1 | tail -n 15
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "bazel test"

step "done"
[ "$status" -eq 0 ] && echo "ALL PASSED" || echo "SOMETHING FAILED"
exit "$status"
