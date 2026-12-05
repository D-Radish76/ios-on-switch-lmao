#!/bin/bash
# The card steps of the iOS 17 direct boot: card_xnu.sh with its own approval word, record and stash (ERISTA_IOS17_CARD.md). Run from the
# repository root, after the iOS container is on the card's iOS partition.
#
#     tools/package/card_ios17.sh record  PKG
#     tools/package/card_ios17.sh check   PKG CARD
#     tools/package/card_ios17.sh apply   PKG CARD --approved ios-ios17-boot
#     tools/package/card_ios17.sh verify  CARD
#     tools/package/card_ios17.sh restore CARD --approved ios-ios17-boot
#
# A later package on a card that apply already did (the container, the stash and the old record stay; only changed FAT files are written):
#     RECORD=~/ios17-record-2.txt tools/package/card_ios17.sh record PKG2
#     RECORD=~/ios17-record-2.txt tools/package/card_ios17.sh update-check PKG2 CARD ~/ios17-record.txt
#     RECORD=~/ios17-record-2.txt tools/package/card_ios17.sh update PKG2 CARD ~/ios17-record.txt --approved ios-ios17-boot
#     RECORD=~/ios17-record-2.txt tools/package/card_ios17.sh verify CARD
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
export APPROVAL=ios-ios17-boot
export RECORD="${RECORD:-$HOME/ios17-record.txt}"
export STASH_NAME=_ios17_stash
exec "$here/card_xnu.sh" "$@"
