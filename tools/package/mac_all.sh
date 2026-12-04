#!/bin/bash
# One command for the Mac side of the diagnostic work: tests, the derived-image check, the C1 and T2-L packages, their audits and the
# package checks, and the hashes to send back. Run from the repository root. It builds and reads; it writes nothing to a card, to
# ~/t4a1-verified-97931839f or to any device.
#
#     tools/package/mac_all.sh [OUT_DIR]        (default ~/mac-all)
set -u
out="${1:-$HOME/mac-all-$(date +%Y%m%d-%H%M%S)}"
mkdir -p "$out"
rm -rf "$out/derived"
status=0
failed=("")
step() { printf '\n== %s\n' "$1"; }
fail() { printf 'FAILED: %s\n' "$1"; status=1; failed+=("$1"); }

step "bazel test (diagnostic host tests and package tests)"
bazel test --keep_going --test_output=errors \
  //tools/package/test/... //boot/diag/loader/test/... //kits/SwitchFan/... 2>&1 | tee "$out/bazel-test.log" | tail -n 25
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "bazel test"

step "bazel build the four packages"
bazel build //boot:diag_t4a2 //boot:diag_t4a3 //boot:diag_t2l //boot:diag_t3w 2>&1 | tail -n 5
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "bazel build"

step "derived images beside their parents (host clang)"
python3 tools/package/derived_check.py --out "$out/derived" || fail "derived_check"

check_package() { # name entry title ident audit-flags...
  name="$1"; entry="$2"; title="$3"; ident="$4"; shift 4
  dir="bazel-bin/boot/$name"
  step "$name: object audit"
  python3 tools/package/diag_mmio_audit.py --disassembly "$dir/loader.dis" --uboot-image "$dir/loader.uboot.bin" "$@" | tail -n 2 | cut -c1-160
  [ "${PIPESTATUS[0]}" -eq 0 ] || fail "$name audit"
  step "$name: package check"
  python3 tools/package/diag_package_check.py --package "$dir/package" --loader "$dir/loader.uboot.bin" \
    --entry "$entry" --title "$title" --ident "$ident" | tail -n 3
  [ "${PIPESTATUS[0]}" -eq 0 ] || fail "$name package check"
  step "$name: hashes"
  (cd "$dir/package" && find . -type f | sort | xargs shasum -a 256)
  shasum -a 256 "$dir/loader.uboot.bin"
}
check_package diag_t4a2 ios-diag-t4a2 "iOS Diag T4A2" iDiagA2 --t4a1
check_package diag_t4a3 ios-diag-t4a3 "iOS Diag T4A3" iDiagA3 --t4a1 --t4a3
check_package diag_t3w ios-diag-t3w "iOS Diag T3W" iDiagW3 --t3 --t3w
check_package diag_t2l ios-diag-t2l "iOS Diag T2L" iDiagT2L --t2 --t2-sources boot/diag/loader

step "T2-L parameters"
python3 tools/package/t2l_params.py && echo "consistent (status: $(sed -n 's/^T2L_PARAMS_STATUS = //p' boot/diag/t2l_params.bzl))"

step "done"
if [ "$status" -eq 0 ]; then echo "ALL PASSED"; else echo "FAILED STEPS: ${failed[*]:-}"; echo "see above and $out"; fi
exit "$status"
