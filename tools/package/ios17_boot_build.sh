#!/bin/bash
# The one build of //boot:erista_ios17_boot with its flag on: the package whose board table boots the Erista. It refuses without the
# owner's written approval word, never touches a card, and ends by checking what it built. Run from the repository root.
#
#     tools/package/ios17_boot_build.sh --approved ios-ios17-build
#
# With --status-file as a third word the package also carries switch-status-file=1 (ERISTA_STATUS_FILE.md): the debug kernel then keeps
# its status pages in /private/var/Switch/status-*.bin on the Data volume. The word is checked both ways: it must be in the boot-args
# of that build, exactly once, and in no build without the flag.
set -u
[ "${1:-}" = "--approved" ] && [ "${2:-}" = "ios-ios17-build" ] || { echo "REFUSED: needs --approved ios-ios17-build, after the owner's written approval" >&2; exit 2; }
status_file=0
case "${3:-}" in
  "") ;;
  --status-file) status_file=1 ;;
  *) echo "REFUSED: unknown word '${3}' (only --status-file)" >&2; exit 2 ;;
esac
[ "$#" -le 3 ] || { echo "REFUSED: too many words" >&2; exit 2; }
status=0
fail() { printf 'FAILED: %s\n' "$1"; status=1; }
flags=(--config=ios17 --//install:prebuilt=local --//kernel:early_trace=true --//boot:erista_ios17_boot_run=true)
[ "$status_file" -eq 1 ] && flags+=(--//boot:erista_ios17_status_file=true)
log=$(mktemp -t ios17_boot_build.XXXXXX)

# The cooling driver and the accelerator stub are compiled and linked here, into the kernel this package carries.
bazel build "${flags[@]}" --output_groups=+loader //boot:erista_ios17_boot //kernel:prelinked \
  //drivers/SwitchPower:SwitchEristaFan //drivers/SwitchAccelStub:SwitchAccelStub >"$log" 2>&1 || { tail -n 60 "$log"; echo "FAILED: build (full log: $log)"; exit 1; }
tail -n 3 "$log"
python3 tools/package/first_xnu_check.py kernel bazel-bin/kernel/kernel.macho || fail "first_xnu_check kernel"
nm_out=$(nm bazel-bin/kernel/kernel.macho 2>/dev/null | grep -c "switch_erista_fan_start\|switch_erista_fan_arm_start_cap")
if [ "${nm_out:-0}" -ge 2 ]; then echo "kernel links switch_erista_fan_start and switch_erista_fan_arm_start_cap"; else echo "WARNING: nm found ${nm_out:-0} of 2 Erista fan entry points in the kernel (a stripped kernel shows none); the driver target itself built"; fi
resolve() { local p="$1"; [ -e "$p" ] || p="$(bazel info "${flags[@]}" execution_root 2>/dev/null)/$1"; printf '%s' "$p"; }
loader_rel=$(bazel cquery "${flags[@]}" --output=files --output_groups=loader //boot:erista_ios17_boot 2>"$log.q1" | grep 'loader.uboot.bin$' | tail -n 1)
package_rel=$(bazel cquery "${flags[@]}" --output=files //boot:erista_ios17_boot 2>"$log.q2" | tail -n 1)
[ -n "$loader_rel" ] && [ -n "$package_rel" ] || { echo "FAILED: cquery gave no loader or package path (stderr: $log.q1, $log.q2)"; exit 1; }
loader=$(resolve "$loader_rel"); package=$(resolve "$package_rel"); work=$(dirname "$loader")
echo "loader:  $loader"; echo "package: $package"
[ -f "$loader" ] && [ -f "$package/switchroot/ios/bl33.bin" ] || { echo "FAILED: files not found at the cquery paths"; exit 1; }

python3 tools/package/first_xnu_check.py margin "$loader" || fail "loader margin"
python3 tools/package/first_xnu_check.py slot "$package/switchroot/ios/bl33.bin" --loader "$loader" || fail "loader slot"
derived=$(find "$work" -path '*boards/SwitchBoard.h' | head -n 1)
if [ -z "$derived" ]; then
  fail "no derived board table beside the loader"
else
  python3 tools/package/board_header.py verify --board erista --header kits/SwitchBoard/SwitchBoard.h --derived "$derived" || fail "derived board table"
  grep -n 'X(ERISTA' "$derived"
fi
args=$(find "$work" -name boot-args.txt | head -n 1)
if [ -z "$args" ]; then fail "no boot-args.txt beside the loader"; else
  cat "$args"
  grep -q 'switch-no-sd-uhs=1' "$args" || fail "boot-args lack switch-no-sd-uhs=1"
  grep -q 'switch_stop_after_vm' "$args" && fail "boot-args carry the VM-done stop"
  if [ "$status_file" -eq 1 ]; then
    [ "$(grep -o 'switch-status-file=1' "$args" | wc -l)" -eq 1 ] && ! grep -q 'switch-status-file=[^1]\|switch-status-file=1[0-9a-z]' "$args" || fail "boot-args lack exactly one switch-status-file=1"
    save_symbols=$(nm bazel-bin/kernel/kernel.macho 2>/dev/null | grep -c "switch_save_exec\|switch_save_look\|switch_save_data_mounted")
    [ "${save_symbols:-0}" -ge 3 ] || fail "the kernel lacks SwitchSave's entry points (found ${save_symbols:-0} of 3)"
    grep -q '#define STATUS_MARKS 0' kernel/switch/diag/status.c || fail "STATUS_MARKS is not 0"
  else
    grep -q 'switch-status-file' "$args" && fail "boot-args carry the status file word without its flag"
  fi
fi
shasum -a 256 "$loader" "$package"/switchroot/*/* "$package"/bootloader/*/*
tools/package/card_ios17.sh record "$package" || fail "card record (an earlier record is kept: remove ~/ios17-record.txt only after looking at it)"
[ "$status" -eq 0 ] && echo "BUILT AND CHECKED. Nothing was written to a card." || echo "SOMETHING FAILED"
exit "$status"
