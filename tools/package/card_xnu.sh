#!/bin/bash
# The card steps of the first XNU run (ERISTA_FIRST_XNU_RUN.md rows 5 and 6). Run from the repository root.
#
#     tools/package/card_xnu.sh record  PKG                     the five card files' hashes, taken from the package once
#     tools/package/card_xnu.sh check   PKG CARD                reads only: package against the record, the card, a dry run
#     tools/package/card_xnu.sh apply   PKG CARD --approved ios-first-xnu
#     tools/package/card_xnu.sh verify  CARD                    after the card is re-inserted: the five files against the record
#     tools/package/card_xnu.sh restore CARD --approved ios-first-xnu
#     tools/package/card_xnu.sh update-check PKG CARD OLD_RECORD       reads only, with RECORD set to the new package's record
#     tools/package/card_xnu.sh update       PKG CARD OLD_RECORD --approved ios-first-xnu
#
# The package is the first XNU package Bazel built (erista-first-xnu). Only five of its files go on the card: bootloader/ini/ios.ini,
# bootloader/res/icon_ios_hue.bmp and switchroot/ios/{bl31.bin,bl33.bin,bootlogo.bmp}. overlay/, bootstrap/ and installer-bundle.json
# stay off: the run stops after arm_vm_init and has no root. The package overwrites an existing iOS entry, so apply moves every
# bootloader/ini/ios*.ini, the old icon and the old switchroot/ios into _first_xnu_stash first, and restore puts them back after
# removing the five new files (each only if it still hashes as recorded). Nothing else on the card is touched.
#
# update replaces the files of a later package on a card that apply already did: RECORD names the new package's record (taken with
# record), OLD_RECORD the one apply was done under. It refuses unless the card holds exactly the old record's files, and it rewrites
# only the files whose hash differs. The stash is not touched and no partition is: only FAT files are written, so the iOS container
# stays. Run it the other way round (the old package, its record as RECORD) to go back. restore afterwards needs the newer RECORD.
set -eu
action="$1"; shift
FILES="bootloader/ini/ios.ini bootloader/res/icon_ios_hue.bmp switchroot/ios/bl31.bin switchroot/ios/bl33.bin switchroot/ios/bootlogo.bmp"
# The iOS 17 boot adds files that must be new on the card (for example bootloader/payloads/install-ios.bin when the root partition is
# still to be written): EXTRA_FILES="path ..." lists them, relative to the package. They are never stashed or overwritten, a name
# already on the card refuses, and restore removes each one only if it still hashes as recorded.
EXTRA="${EXTRA_FILES:-}"
FILES="$FILES $EXTRA"
record="${RECORD:-$HOME/first-xnu-record.txt}"
if command -v shasum >/dev/null; then SHA="shasum -a 256"; else SHA=sha256sum; fi
sha() { $SHA "$@"; }
die() { echo "REFUSED: $*" >&2; exit 1; }
# card_ios17.sh sets these three for the iOS 17 boot, so one run's approval word, record and stash cannot be taken for the other's.
stash="${STASH_NAME:-_first_xnu_stash}"
APPROVAL="${APPROVAL:-ios-first-xnu}"
list() { (cd "$1" && find bootloader switchroot "$stash" -type f 2>/dev/null | LC_ALL=C sort | xargs $SHA); }
approved() { [ "${1:-}" = "--approved" ] && [ "${2:-}" = "$APPROVAL" ] || die "$action needs --approved $APPROVAL, after the owner's written approval"; }

package_ok() {
  pkg="${1%/}"; [ -d "$pkg" ] || die "no package directory $pkg"
  for f in $FILES; do [ -f "$pkg/$f" ] || die "the package lacks $f"; done
  [ -z "$(find "$pkg" -name '._*' -print -quit)" ] || die "the package holds ._ files"
  grep -q '^\[iOS\]$' "$pkg/bootloader/ini/ios.ini" && grep -q '^boot_prefixes=/switchroot/ios/$' "$pkg/bootloader/ini/ios.ini" || die "ios.ini is not the iOS entry"
}
card_ok() {
  card="${1%/}"
  [ -d "$card/bootloader" ] && [ -d "$card/switchroot" ] || die "$card does not look like the hekate card"
  [ ! -e "$card/$stash" ] || die "$card/$stash already exists: look at it, nothing is moved over it"
  for f in $EXTRA; do [ ! -e "$card/$f" ] || die "$f is already on the card: extra files are never overwritten"; done
}
recorded() { awk -v f="$2" '$2 == f { print $1 }' "$1"; } # RECORD FILE: its hash
update_ok() { # PKG CARD OLD_RECORD
  package_ok "$1"; card="${2%/}"; old="$3"
  [ -d "$card/bootloader" ] && [ -d "$card/switchroot" ] || die "$card does not look like the hekate card"
  [ -d "$card/$stash" ] || die "no $stash on the card: update follows an apply"
  [ -s "$record" ] && [ -s "$old" ] || die "update needs both records: RECORD (new) and $old"
  [ "$record" != "$old" ] || die "the new record and the old record are one file"
  against_record "$pkg"
  for f in $FILES; do
    [ -n "$(recorded "$record" "$f")" ] && [ -n "$(recorded "$old" "$f")" ] || die "$f is not in both records"
  done
  (cd "$card" && sha -c "$old") >/dev/null || die "the card does not hold the old record's files: something else changed them, nothing is replaced"
  [ -z "$(find "$card/bootloader" "$card/switchroot" -name '._*' -o -name '*.new' | head -1)" ] || die "a ._ or .new file is on the card"
}
against_record() { # DIR
  (cd "$1" && sha -c "$record") || die "a file differs from the record $record"
}

case "$action" in
  record)
    package_ok "$1"
    [ ! -e "$record" ] || die "$record exists: it is the reported hashes of this package, not overwritten"
    (cd "$pkg" && sha $FILES) > "$record"
    cat "$record"; echo "recorded in $record: report these hashes before the card is touched"
    ;;
  check)
    package_ok "$1"; card_ok "$2"
    [ -s "$record" ] || die "no record $record: run record on the package first"
    against_record "$pkg"; echo "package matches the record (5 files)"
    echo "on the card now that apply would move aside:"
    (cd "$card" && ls bootloader/ini/ios*.ini bootloader/res/icon_ios_hue.bmp 2>/dev/null; [ -d switchroot/ios ] && find switchroot/ios -type f) || true
    echo "other inis (left alone, they stay in hekate's list):"; (cd "$card" && ls bootloader/ini | grep -v '^ios') || true
    list "$card" > "$HOME/first-xnu-before.txt"; echo "card listed in ~/first-xnu-before.txt"
    ;;
  apply)
    package_ok "$1"; card_ok "$2"; approved "${3:-}" "${4:-}"
    [ -s "$HOME/first-xnu-before.txt" ] || die "no ~/first-xnu-before.txt: run check first so the card as it was is on record"
    against_record "$pkg"
    mkdir -p "$card/$stash/ini" "$card/$stash/res"
    for ini in "$card"/bootloader/ini/ios*.ini; do [ -e "$ini" ] && mv -n "$ini" "$card/$stash/ini/"; done
    [ -e "$card/bootloader/res/icon_ios_hue.bmp" ] && mv -n "$card/bootloader/res/icon_ios_hue.bmp" "$card/$stash/res/"
    [ -d "$card/switchroot/ios" ] && mv -n "$card/switchroot/ios" "$card/$stash/switchroot-ios"
    mkdir -p "$card/bootloader/ini" "$card/bootloader/res" "$card/switchroot/ios"
    for f in $FILES; do mkdir -p "$(dirname "$card/$f")"; cp -n "$pkg/$f" "$card/$f"; done
    sync
    against_record "$card"; echo "copied and hashed on the card (5 files); eject, re-insert, then run verify"
    list "$card" > "$HOME/first-xnu-after.txt"
    ;;
  update-check)
    update_ok "$1" "$2" "$3"
    for f in $FILES; do
      if [ "$(recorded "$old" "$f")" = "$(recorded "$record" "$f")" ]; then echo "kept      $f"; else echo "replaced  $f"; fi
    done
    list "$card" > "$record.update-before"; echo "card listed in $record.update-before"
    ;;
  update)
    update_ok "$1" "$2" "$3"; approved "${4:-}" "${5:-}"
    [ -s "$record.update-before" ] || die "no $record.update-before: run update-check first"
    for f in $FILES; do
      [ "$(recorded "$old" "$f")" != "$(recorded "$record" "$f")" ] || continue
      cp "$pkg/$f" "$card/$f.new"
      echo "$(recorded "$record" "$f")  $f.new" | (cd "$card" && sha -c -) >/dev/null || { rm -f "$card/$f.new"; die "$f did not copy intact: the old file stays"; }
      mv -f "$card/$f.new" "$card/$f"
    done
    sync
    against_record "$card"
    list "$card" > "$record.update-after"
    [ "$(grep "  $stash/" "$record.update-before" || true)" = "$(grep "  $stash/" "$record.update-after" || true)" ] || die "the stash changed"
    echo "replaced files hashed on the card; eject, re-insert, then run verify with RECORD=$record"
    ;;
  verify)
    card="${1%/}"; [ -s "$record" ] || die "no record $record"
    against_record "$card"
    [ -z "$(find "$card/bootloader" "$card/switchroot" -name '._*' -print -quit)" ] || die "._ files on the card"
    [ "$(ls "$card"/bootloader/ini/ios*.ini | wc -l | tr -d ' ')" = 1 ] || die "another ios*.ini is still on the card"
    echo "the card holds the five recorded files after the re-insert, and ios.ini is the only ios*.ini"
    ;;
  restore)
    card="${1%/}"; approved "${2:-}" "${3:-}"
    [ -s "$HOME/first-xnu-before.txt" ] || die "no ~/first-xnu-before.txt: the card as it was is not on record"
    [ -d "$card/$stash" ] || die "no $stash on the card"
    for f in $FILES; do
      [ -e "$card/$f" ] || continue
      grep "  $f\$" "$record" | (cd "$card" && sha -c -) >/dev/null || die "$f is not the recorded file: not removed"
    done
    for f in $FILES; do [ -e "$card/$f" ] && rm "$card/$f"; done
    rmdir "$card/switchroot/ios" 2>/dev/null || true
    for name in $(cd "$card/$stash/ini" 2>/dev/null && ls); do
      [ ! -e "$card/bootloader/ini/$name" ] || die "$name is already in bootloader/ini"; mv -n "$card/$stash/ini/$name" "$card/bootloader/ini/"
    done
    for name in $(cd "$card/$stash/res" 2>/dev/null && ls); do mv -n "$card/$stash/res/$name" "$card/bootloader/res/"; done
    [ -d "$card/$stash/switchroot-ios" ] && { [ ! -e "$card/switchroot/ios" ] || die "switchroot/ios is not empty"; mv -n "$card/$stash/switchroot-ios" "$card/switchroot/ios"; }
    rmdir "$card/$stash/ini" "$card/$stash/res" "$card/$stash" 2>/dev/null || echo "$stash is not empty: look at it"
    list "$card" > "$HOME/first-xnu-restored.txt"
    echo "lines of the old card that changed or went missing: $(diff "$HOME/first-xnu-before.txt" "$HOME/first-xnu-restored.txt" | grep -c '^[<>]' || true)"
    ;;
  *) die "action is record, check, apply, update-check, update, verify or restore" ;;
esac
