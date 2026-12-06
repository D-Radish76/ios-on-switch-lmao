#!/bin/bash
# What a run left on the card's APFS Data volume (crash reports, unified log, launchd and our own logs), copied to a folder
# on the Mac. The volume is mounted read only and nothing is written to it.
#
#   read_run_logs.sh list                                  what the Mac sees on external disks
#   read_run_logs.sh read diskNsM OUT_DIR --card diskN     mount the Data volume diskNsM read only, copy, unmount
#
# diskNsM is the APFS volume (not the container or the partition) and diskN the card's whole disk: the volume is accepted
# only when its container's physical store is on that disk. A volume name or UUID is never used to find it, because a
# disk image on the Mac can carry the same ones.
#
# SWITCH_LOG_ROOT=<dir> reads from a folder laid out like the Data volume instead of a disk (the host test does).
set -u

# Paths on the Data volume (iOS's /private/var). Directories are copied whole, the patterns are searched for.
DIRS="Switch log Logs mobile/Library/Logs root/Library/Logs db/diagnostics db/uuidtext"
SEARCH_UNDER="containers/Shared/SystemGroup"
BIGGEST_K=131072

LIST_FILE=""
MOUNTED_BY_US=""
STATUS=0

fail() { echo "FAILED: $*" >&2; exit 1; }

# Runs on every exit: the temporary list goes, and a volume this script mounted is unmounted. A volume that will not
# unmount is reported and makes the run fail, whatever else happened.
cleanup() {
  [ -n "$LIST_FILE" ] && rm -f "$LIST_FILE"
  if [ -n "$MOUNTED_BY_US" ]; then
    if diskutil unmount "/dev/$MOUNTED_BY_US" >/dev/null 2>&1; then
      MOUNTED_BY_US=""
    else
      echo "FAILED: could not unmount /dev/$MOUNTED_BY_US; run: diskutil unmount /dev/$MOUNTED_BY_US" >&2
      exit 1
    fi
  fi
}
trap cleanup EXIT
trap 'exit 130' INT TERM

# value KEY: the value of a key of the plist in $PLIST ("true" and "false" for booleans), empty when it has none.
value() { printf '%s' "$PLIST" | plutil -extract "$1" raw -o - - 2>/dev/null; }

info_plist() { diskutil info -plist "/dev/$1" 2>/dev/null; }

whole_disk_of() { printf '%s' "$1" | sed 's/s[0-9][0-9]*$//'; }

# need_false / need_true KEY WHAT: the plist's key must be exactly that boolean; a missing key refuses too.
need() {
  [ "$(value "$1")" = "$2" ] || fail "$3: $1 is '$(value "$1")', expected '$2'"
}

list_disks() {
  diskutil list external physical || fail "diskutil list"
  echo
  diskutil apfs list || true
  echo
  echo "Pick the volume whose Role is Data on the card, and the card's whole disk, then run:"
  echo "  $0 read disk15s2 OUT_DIR --card disk14"
}

# What the card's volume is, checked from the structured data: APFS, on external removable media, in a container whose
# physical store sits on the card's disk, and the Data role.
check_volume() {
  vol="$1"; card="$2"
  PLIST="$(info_plist "$vol")"
  [ -n "$PLIST" ] || fail "no information for $vol"
  need FilesystemType apfs "$vol"
  need Internal false "$vol"
  need RemovableMedia true "$vol"
  [ "$(value APFSSnapshot)" != "true" ] || fail "$vol is a snapshot"
  container="$(value APFSContainerReference)"
  store="$(value APFSPhysicalStores.0.APFSPhysicalStore)"
  [ -n "$container" ] || fail "$vol has no APFS container"
  [ -n "$store" ] || fail "$vol's container $container has no physical store"
  [ -z "$(value APFSPhysicalStores.1.APFSPhysicalStore)" ] || fail "$container has more than one physical store"
  store_disk="$(whole_disk_of "$store")"
  [ "$store_disk" = "$card" ] || fail "$vol is on $store_disk (store $store), not on the card $card"
  PLIST="$(info_plist "$store")"
  [ -n "$PLIST" ] || fail "no information for the physical store $store"
  need Internal false "store $store"
  need RemovableMedia true "store $store"
  PLIST="$(info_plist "$card")"
  [ -n "$PLIST" ] || fail "no information for $card"
  need Internal false "disk $card"
  need RemovableMedia true "disk $card"
  protocol="$(value BusProtocol)"
  [ "$protocol" != "Disk Image" ] || fail "$card is a disk image, not a card"
  echo "$vol: APFS in $container, store $store on $card (${protocol:-bus unknown}), external, removable"
  check_role "$vol" "$container"
}

# The Data role from `diskutil apfs list`: the volume must list it among its Roles.
check_role() {
  vol="$1"; container="$2"
  PLIST="$(diskutil apfs list -plist "$container" 2>/dev/null)"
  [ -n "$PLIST" ] || fail "diskutil apfs list gave nothing for $container"
  i=0
  while [ -n "$(value Containers.0.Volumes.$i.DeviceIdentifier)" ]; do
    if [ "$(value Containers.0.Volumes.$i.DeviceIdentifier)" = "$vol" ]; then
      j=0
      while [ -n "$(value Containers.0.Volumes.$i.Roles.$j)" ]; do
        if [ "$(value Containers.0.Volumes.$i.Roles.$j)" = "Data" ]; then
          echo "$vol: role Data"
          return 0
        fi
        j=$((j + 1))
      done
      fail "$vol is not a Data volume (roles: $(value Containers.0.Volumes.$i.Roles.0))"
    fi
    i=$((i + 1))
  done
  fail "$vol is not a volume of $container"
}

# Mounted read only and nothing else: an existing mount must unmount first, and the mount must report not writable.
mount_read_only() {
  vol="$1"
  PLIST="$(info_plist "$vol")"
  if [ -n "$(value MountPoint)" ]; then
    diskutil unmount "/dev/$vol" >/dev/null 2>&1 || fail "$vol is mounted at $(value MountPoint) and will not unmount; close what uses it"
  fi
  diskutil mount readOnly "/dev/$vol" >/dev/null || fail "mount readOnly $vol"
  MOUNTED_BY_US="$vol"
  PLIST="$(info_plist "$vol")"
  MOUNT="$(value MountPoint)"
  [ -n "$MOUNT" ] || fail "$vol has no mount point after the mount"
  [ "$(value WritableVolume)" = "false" ] || fail "$vol mounted writable (WritableVolume is '$(value WritableVolume)')"
}

copy_out() {
  root="$1"; out="$2"
  [ -d "$root" ] || fail "no such folder: $root"
  parent="$(dirname "$out")"
  [ -d "$parent" ] || fail "no such folder: $parent"
  out="$(cd "$parent" && pwd)/$(basename "$out")"; root="$(cd "$root" && pwd)"
  case "$out/" in "$root"/*) fail "OUT_DIR is inside the volume";; esac
  mkdir -p "$out" || fail "cannot create $out"
  LIST_FILE="$(mktemp)"
  : >"$LIST_FILE"
  for d in $DIRS; do
    [ -e "$root/$d" ] && (cd "$root" && find "$d" -type f -size -${BIGGEST_K}k 2>/dev/null) >>"$LIST_FILE"
  done
  [ -d "$root/$SEARCH_UNDER" ] && (cd "$root" && find "$SEARCH_UNDER" -type f -size -${BIGGEST_K}k -path '*/Library/Logs/*' 2>/dev/null) >>"$LIST_FILE"
  (cd "$root" && find mobile/Library -maxdepth 4 -type f -size -${BIGGEST_K}k \( -name '*.ips' -o -name '*.crash' -o -name '*.panic' \) 2>/dev/null) >>"$LIST_FILE"
  sort -u "$LIST_FILE" -o "$LIST_FILE"
  count="$(wc -l <"$LIST_FILE" | tr -d ' ')"
  echo "$count files found"
  [ "$count" -gt 0 ] || { echo "nothing to copy: no log folders on this volume"; return 0; }
  (cd "$root" && tar -cf - -T "$LIST_FILE") | (cd "$out" && tar -xf -)
  copy_status=("${PIPESTATUS[@]}")
  [ "${copy_status[0]}" -eq 0 ] && [ "${copy_status[1]}" -eq 0 ] || fail "copy"
  echo "copied to $out"
  (cd "$out" && find . -type f | sed 's|^\./||' | awk -F/ '{print $1"/"$2"/"$3}' | sort | uniq -c | sort -rn | head -30)
  echo "crash reports: $(cd "$out" && find . -type f \( -name '*.ips' -o -name '*.crash' \) | wc -l | tr -d ' ')"
  echo "unified log files: $(cd "$out" && find . -type f -name '*.tracev3' | wc -l | tr -d ' ')"
  echo "empty files: $(cd "$out" && find . -type f -size 0 | wc -l | tr -d ' ')"
}

case "${1:-}" in
list)
  list_disks
  ;;
read)
  [ $# -eq 5 ] && [ "$4" = "--card" ] || fail "usage: $0 read diskNsM OUT_DIR --card diskN"
  dev="$2"; card="$5"
  printf '%s' "$dev" | grep -Eq '^disk[0-9]+s[0-9]+$' || fail "not a volume like disk15s2: $dev"
  printf '%s' "$card" | grep -Eq '^disk[0-9]+$' || fail "not a whole disk like disk14: $card"
  if [ -n "${SWITCH_LOG_ROOT:-}" ]; then
    copy_out "$SWITCH_LOG_ROOT" "$3"
    exit 0
  fi
  check_volume "$dev" "$card"
  mount_read_only "$dev"
  copy_out "$MOUNT" "$3"
  ;;
*)
  fail "usage: $0 list | $0 read diskNsM OUT_DIR --card diskN"
  ;;
esac
