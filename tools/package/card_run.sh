#!/bin/bash
# The card steps of one diagnostic run, after the package has been built on the Mac. Run from the repository root.
#
#     tools/package/card_run.sh ENTRY check   PKG CARD
#     tools/package/card_run.sh ENTRY apply   PKG CARD --approved ENTRY
#     tools/package/card_run.sh ENTRY restore PKG CARD
#
# ENTRY is ios-diag-t2l, ios-diag-t4a2, ios-diag-t4a3 or ios-diag-t3w (or another with RECORDS="file ..." set). PKG is the package directory Bazel built, CARD the
# mounted card. check only reads: it compares the package with the recorded hashes, lists the card, looks for a name collision and
# shows the copy as a dry run. apply writes the card and needs the owner's written approval, repeated on the command line as
# --approved ENTRY. restore puts the stashed inis back. Nothing is ever deleted except the emptied _ini_stash.
set -eu
entry="$1"; action="$2"; pkg="${3%/}"; card="${4%/}"; shift 4 || true
here="$(cd "$(dirname "$0")/../.." && pwd)"
case "$entry" in
  ios-diag-t2l)  records="${RECORDS:-$here/boot/diag/erista-t2l-package-hashes.txt}" ;;
  ios-diag-t4a2) records="${RECORDS:-$here/boot/diag/erista-t4a2-package-hashes.txt $here/boot/diag/erista-t4a2-package-hashes-mac.txt}" ;;
  ios-diag-t4a3) records="${RECORDS:-$here/boot/diag/erista-t4a3-package-hashes.txt}" ;;
  ios-diag-t3w)  records="${RECORDS:-$here/boot/diag/erista-t3w-package-hashes.txt}" ;;
  *) records="${RECORDS:?no hash record for this entry: set RECORDS}" ;;
esac
if command -v shasum >/dev/null; then SHA="shasum -a 256"; else SHA=sha256sum; fi
sha() { $SHA "$@"; }
tag="${entry#ios-diag-}"
list() { (cd "$1" && find bootloader switchroot _ini_stash -type f 2>/dev/null | LC_ALL=C sort | xargs $SHA); }
copy() { # dry-run flag first: n or w
  if command -v rsync >/dev/null; then rsync -rtv$([ "$1" = n ] && echo n) --ignore-existing "$pkg"/ "$card"/
  elif [ "$1" = n ]; then (cd "$pkg" && find . -type f)
  else cp -Rn "$pkg"/. "$card"/; fi
}
die() { echo "REFUSED: $*" >&2; exit 1; }

check_package() {
  [ -d "$pkg" ] || die "no package directory $pkg"
  local files; files=$(cd "$pkg" && find . -type f | sed 's#^\./##' | LC_ALL=C sort)
  local want; want=$(cat $records | grep -v '^#' | grep -v 'loader.uboot.bin' | awk '{print $2}' | LC_ALL=C sort)
  [ "$files" = "$want" ] || die "the package files are not the four recorded ones: $(echo $files)"
  cat $records | grep -v '^#' | grep -v 'loader.uboot.bin' | (cd "$pkg" && sha -c -) || die "a package file differs from the record"
  echo "package matches the record (4 files)"
}
check_card() {
  [ -d "$card/bootloader" ] && [ -d "$card/switchroot" ] || die "$card does not look like the hekate card"
  [ ! -e "$card/bootloader/ini/$entry.ini" ] && [ ! -e "$card/switchroot/$entry" ] || die "$entry is already on the card"
  if grep -ril "ini-$tag\|diag $tag" "$card/bootloader/ini" >/dev/null 2>&1; then die "an ini on the card already names this run"; fi
  [ ! -e "$card/_ini_stash" ] || die "$card/_ini_stash already exists: look at it, nothing is moved over it"
  echo "no collision"
  list "$card" > "$HOME/$tag-before.txt"; echo "card listed in ~/$tag-before.txt"
}

case "$action" in
  check)
    check_package; check_card
    echo "dry run of the copy (writes nothing):"; copy n
    ;;
  apply)
    [ "${1:-}" = "--approved" ] && [ "${2:-}" = "$entry" ] || die "apply needs --approved $entry, after the owner's written approval"
    check_package; check_card
    mkdir "$card/_ini_stash"
    for ini in "$card"/bootloader/ini/ios-diag-*.ini; do [ -e "$ini" ] && mv -n "$ini" "$card/_ini_stash/"; done
    copy w; sync
    (cd "$card" && cat $records | grep -v '^#' | grep -v 'loader.uboot.bin' | sha -c -)
    list "$card" > "$HOME/$tag-after.txt"
    echo "card now against before (the four new files; the moved inis show under _ini_stash):"
    diff "$HOME/$tag-before.txt" "$HOME/$tag-after.txt" || true
    ;;
  restore)
    [ -s "$HOME/$tag-before.txt" ] || die "no ~/$tag-before.txt: the card as it was is not on record"
    [ -d "$card/_ini_stash" ] || die "no _ini_stash on the card"
    stashed=$(cd "$card/_ini_stash" && ls *.ini 2>/dev/null || true)
    for name in $stashed; do
      [ ! -e "$card/bootloader/ini/$name" ] || die "$name is already in bootloader/ini: nothing is moved over it"
      grep -q "  bootloader/ini/$name\$" "$HOME/$tag-before.txt" || die "$name was not in bootloader/ini when the card was listed"
    done
    for name in $stashed; do mv -n "$card/_ini_stash/$name" "$card/bootloader/ini/"; done
    for name in $stashed; do grep "  bootloader/ini/$name\$" "$HOME/$tag-before.txt"; done | (cd "$card" && sha -c -) || die "a restored ini differs from the card as it was"
    rmdir "$card/_ini_stash" 2>/dev/null || echo "_ini_stash is not empty: look at it"
    list "$card" > "$HOME/$tag-restored.txt"
    echo "restored; compare ~/$tag-before.txt with ~/$tag-restored.txt: only the four $entry lines may be new"
    echo "lines of the old card that changed or went missing: $(diff "$HOME/$tag-before.txt" "$HOME/$tag-restored.txt" | grep -c '^<' || true)"
    ;;
  *) die "action is check, apply or restore" ;;
esac
