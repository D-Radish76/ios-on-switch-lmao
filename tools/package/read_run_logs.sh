#!/bin/bash
# What a run left on the card's APFS Data volume (crash reports, unified log, launchd and our own logs), copied to a folder
# on the Mac. The volume is mounted read only and nothing is written to it.
#
#   read_run_logs.sh list                     what the Mac sees on external disks
#   read_run_logs.sh read diskNsM OUT_DIR     mount the Data volume diskNsM read only, copy, unmount
#
# SWITCH_LOG_ROOT=<dir> reads from a folder laid out like the Data volume instead of a disk (the host test does).
set -u

# Paths on the Data volume (iOS's /private/var). Directories are copied whole, the patterns are searched for.
DIRS="Switch log Logs mobile/Library/Logs root/Library/Logs db/diagnostics db/uuidtext"
SEARCH_UNDER="containers/Shared/SystemGroup"
BIGGEST_K=131072

fail() { echo "FAILED: $*" >&2; exit 1; }

list_disks() {
  diskutil list external physical || fail "diskutil list"
  echo
  diskutil apfs list || true
  echo
  echo "Pick the volume whose Role is Data (or whose name is Data) on the card, e.g. disk4s1, and run:"
  echo "  $0 read disk4s1 OUT_DIR"
}

copy_out() {
  root="$1"; out="$2"
  [ -d "$root" ] || fail "no such folder: $root"
  parent="$(dirname "$out")"
  [ -d "$parent" ] || fail "no such folder: $parent"
  out="$(cd "$parent" && pwd)/$(basename "$out")"; root="$(cd "$root" && pwd)"
  case "$out/" in "$root"/*) fail "OUT_DIR is inside the volume";; esac
  mkdir -p "$out" || fail "cannot create $out"
  list="$(mktemp)"; trap 'rm -f "$list"' EXIT
  : >"$list"
  for d in $DIRS; do
    [ -e "$root/$d" ] && (cd "$root" && find "$d" -type f -size -${BIGGEST_K}k 2>/dev/null) >>"$list"
  done
  [ -d "$root/$SEARCH_UNDER" ] && (cd "$root" && find "$SEARCH_UNDER" -type f -size -${BIGGEST_K}k -path '*/Library/Logs/*' 2>/dev/null) >>"$list"
  (cd "$root" && find mobile/Library -maxdepth 4 -type f -size -${BIGGEST_K}k \( -name '*.ips' -o -name '*.crash' -o -name '*.panic' \) 2>/dev/null) >>"$list"
  sort -u "$list" -o "$list"
  count="$(wc -l <"$list" | tr -d ' ')"
  echo "$count files found"
  [ "$count" -gt 0 ] || { echo "nothing to copy: no log folders on this volume"; return 0; }
  (cd "$root" && tar -cf - -T "$list") | (cd "$out" && tar -xf -) || fail "copy"
  echo "copied to $out"
  (cd "$out" && find . -type f | sed 's|^\./||' | awk -F/ '{print $1"/"$2"/"$3}' | sort | uniq -c | sort -rn | head -30)
  echo "crash reports: $(cd "$out" && find . -type f \( -name '*.ips' -o -name '*.crash' \) | wc -l | tr -d ' ')"
  echo "unified log files: $(cd "$out" && find . -type f -name '*.tracev3' | wc -l | tr -d ' ')"
  echo "files that read as encrypted or empty: $(cd "$out" && find . -type f -size 0 | wc -l | tr -d ' ') empty"
}

case "${1:-}" in
list)
  list_disks
  ;;
read)
  [ $# -eq 3 ] || fail "usage: $0 read diskNsM OUT_DIR"
  if [ -n "${SWITCH_LOG_ROOT:-}" ]; then
    copy_out "$SWITCH_LOG_ROOT" "$3"
    exit 0
  fi
  dev="$2"
  case "$dev" in disk[0-9]*s[0-9]*) ;; *) fail "not a volume like disk4s1: $dev";; esac
  info="$(diskutil info "/dev/$dev")" || fail "diskutil info $dev"
  echo "$info" | grep -q "File System Personality: *APFS" || fail "$dev is not an APFS volume"
  echo "$info" | grep -q "Device Location: *External" || fail "$dev is not on an external disk"
  echo "$info" | grep -q "Removable Media: *\(Removable\|Yes\)" || fail "$dev is not removable media"
  diskutil unmount "/dev/$dev" >/dev/null 2>&1
  diskutil mount readOnly "/dev/$dev" || fail "mount readOnly $dev"
  mnt="$(diskutil info -plist "/dev/$dev" | plutil -extract MountPoint raw -o - -)"
  [ -n "$mnt" ] || fail "no mount point for $dev"
  diskutil info "/dev/$dev" | grep -q "Read-Only Volume: *Yes" || { diskutil unmount "/dev/$dev" >/dev/null 2>&1; fail "$dev did not mount read only"; }
  copy_out "$mnt" "$3"
  status=$?
  diskutil unmount "/dev/$dev" >/dev/null 2>&1
  exit "$status"
  ;;
*)
  fail "usage: $0 list | $0 read diskNsM OUT_DIR"
  ;;
esac
