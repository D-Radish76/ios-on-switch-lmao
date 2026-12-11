#!/bin/bash
# The Mac side of the iOS 17 direct boot target (//boot:erista_ios17_boot) in one run. Run from the repository root. It never passes
# --//boot:erista_ios17_boot_run=true to a build (the gate-on queries below are aquery, analysis only), never builds the seeded package and
# writes nothing to a card.
#
#     tools/package/ios17_mac_all.sh            (long: it builds the kernel)
set -u
status=0
step() { printf '\n== %s\n' "$1"; }
fail() { printf 'FAILED: %s\n' "$1"; status=1; }
flags=(--config=ios17 --//install:prebuilt=local)
trace=(--//kernel:early_trace=true)
log=$(mktemp -t ios17_mac_all.XXXXXX)

step "kernel with the early trace and the new drivers (must build)"
if bazel build "${flags[@]}" "${trace[@]}" //kernel:prelinked //drivers/SwitchPower:SwitchEristaFan //drivers/SwitchAccelStub:SwitchAccelStub >"$log" 2>&1; then
  tail -n 3 "$log"
  python3 tools/package/first_xnu_check.py kernel bazel-bin/kernel/kernel.macho || fail "first_xnu_check kernel"
else
  fail "kernel or driver build (full log: $log)"; tail -n 60 "$log"
fi

step "release kernel and fan driver (the debug marks must compile out), and the iOS 27 kernel (shared files changed)"
if bazel build "${flags[@]}" --config=release //kernel:prelinked //drivers/SwitchPower:SwitchEristaFan >"$log" 2>&1; then tail -n 3 "$log"; else fail "release kernel build (full log: $log)"; tail -n 60 "$log"; fi
bazel test --test_output=errors "${flags[@]}" --config=release //diagnostics/switch/test:switch_diag_link_test 2>&1 | tail -n 5
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "release switch_diag_link_test"
if bazel build --config=ios27 --//install:prebuilt=local //kernel:prelinked >"$log" 2>&1; then tail -n 3 "$log"; else fail "iOS 27 kernel build (full log: $log)"; tail -n 60 "$log"; fi

step "iOS 17 boot package (boot stays 0 in the board table)"
if ! bazel build "${flags[@]}" "${trace[@]}" --output_groups=+loader //boot:erista_ios17_boot >"$log" 2>&1; then
  fail "erista_ios17_boot build (full log: $log)"; tail -n 60 "$log"
else
  tail -n 3 "$log"
  resolve() { local p="$1"; [ -e "$p" ] || p="$(bazel info "${flags[@]}" execution_root 2>/dev/null)/$1"; printf '%s' "$p"; }
  loader_rel=""; package_rel=""
  if bazel cquery "${flags[@]}" "${trace[@]}" --output=files --output_groups=loader //boot:erista_ios17_boot >"$log.o1" 2>"$log.q1"; then
    loader_rel=$(grep 'loader.uboot.bin$' "$log.o1" | tail -n 1)
  else
    fail "cquery of the loader output group (stderr: $log.q1)"; tail -n 20 "$log.q1"
  fi
  if bazel cquery "${flags[@]}" "${trace[@]}" --output=files //boot:erista_ios17_boot >"$log.o2" 2>"$log.q2"; then
    package_rel=$(tail -n 1 "$log.o2")
  else
    fail "cquery of the package (stderr: $log.q2)"; tail -n 20 "$log.q2"
  fi
  if [ -n "$loader_rel" ] && [ -n "$package_rel" ]; then
    loader=$(resolve "$loader_rel"); package=$(resolve "$package_rel")
    echo "loader:  $loader"; echo "package: $package"
    if [ ! -f "$loader" ] || [ ! -f "$package/switchroot/ios/bl33.bin" ]; then
      fail "the loader or package file was not found at the cquery paths"
    else
      python3 tools/package/first_xnu_check.py margin "$loader" || fail "loader margin"
      python3 tools/package/first_xnu_check.py slot "$package/switchroot/ios/bl33.bin" --loader "$loader" || fail "the package's loader slot"
      shasum -a 256 "$loader" "$package"/switchroot/*/* "$package"/bootloader/*/* 2>/dev/null
      args=$(find "$(dirname "$loader")" -name boot-args.txt | head -n 1)
      if [ -z "$args" ]; then
        echo "WARNING: boot-args.txt not found beside the loader; the words were not checked"
      else
        cat "$args"
        grep -q 'switch-no-sd-uhs=1' "$args" || fail "boot-args lack switch-no-sd-uhs=1"
        grep -q 'switch_stop_after_vm' "$args" && fail "boot-args carry the VM-done stop"
        grep -q 'switch-status-file' "$args" && fail "boot-args carry the status file word without its flag"
      fi
    fi
  else
    fail "the loader or package path was not given by cquery"
  fi
fi

step "builds that must fail (no trace kernel, release)"
if bazel build "${flags[@]}" //boot:erista_ios17_boot >/dev/null 2>&1; then fail "built without early_trace"; else echo "refused, as required"; fi
if bazel build "${flags[@]}" --config=release //boot:erista_ios17_boot >/dev/null 2>&1; then fail "built in release"; else echo "refused, as required"; fi

step "board gate, analysis only (aquery builds nothing)"
q='mnemonic("BoardHeader|BoardAgree", //boot:erista_ios17_boot)'
off=$(bazel aquery "${flags[@]}" "${trace[@]}" "$q" 2>&1)
echo "$off" | grep -q "BoardHeader" && fail "ios17 gate off but a BoardHeader action exists" || echo "ios17 flag off: no BoardHeader action"
first=$(bazel aquery "${flags[@]}" "${trace[@]}" --//boot:erista_boot_run=true "$q" 2>&1)
echo "$first" | grep -q "BoardHeader" && fail "the first XNU flag opened the ios17 target" || echo "first XNU flag on: still no BoardHeader action for ios17"
on=$(bazel aquery "${flags[@]}" "${trace[@]}" --//boot:erista_ios17_boot_run=true "$q" 2>&1)
if echo "$on" | grep -q "BoardHeader"; then
  echo "ios17 flag on: BoardHeader action present (not built)"
  echo "$on" | grep -q -- "--full-run" || fail "the BoardHeader action lacks --full-run"
  echo "$on" | grep -q -- "--stop-after-vm" && fail "the BoardHeader action carries --stop-after-vm"
else
  fail "ios17 flag on: no BoardHeader action"
fi
other=$(bazel aquery "${flags[@]}" "${trace[@]}" --//boot:erista_ios17_boot_run=true 'mnemonic("BoardHeader", //boot:erista_first_xnu)' 2>&1)
echo "$other" | grep -q "BoardHeader" && fail "the ios17 flag opened a first XNU target" || echo "ios17 flag on: first XNU target still closed"

step "tests"
bazel test --keep_going --test_output=errors "${flags[@]}" \
  //tools/package/test:boot_args_test //tools/package/test:boot_args_contract_test //tools/package/test:first_xnu_check_test \
  //tools/package/test:board_header_test //tools/package/test:boot_gate_rule_test //tools/package/test:boot_script_board_test \
  //tools/package/test:card_xnu_test //tools/package/test:read_run_logs_test //tools/package/test:read_status_file_test //tools/package/test:log_activity_test //tools/package/test:erista_package_test //tools/package/test:diag_xnu_port_docs_test \
  //kits/SwitchFan/test:all //kits/SwitchBoard/test:all //boot/loader/test:carveout_gate_test //diagnostics/switch/test/... \
  //kernel/tests:xnu_status_test //kernel/tests:xnu_tally_test //kernel/tests:xnu_save_test //kernel/tests:xnu_save_run_test //kernel/tests:xnu_save_source_test //drivers/NativeMobileDisplay/test:native_scanout_columns_test \
  //drivers/NativeMobileDisplay/test:native_legacy_display_source_test 2>&1 | tail -n 20
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "bazel test"

step "done"
[ "$status" -eq 0 ] && echo "ALL PASSED" || echo "SOMETHING FAILED"
exit "$status"
