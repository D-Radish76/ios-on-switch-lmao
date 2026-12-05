#!/bin/bash
# The card steps of the iOS 17 direct boot: card_xnu.sh with its own approval word, record and stash (ERISTA_IOS17_CARD.md). Run from the
# repository root, after the iOS container is on the card's iOS partition.
#
#     tools/package/card_ios17.sh record  PKG
#     tools/package/card_ios17.sh check   PKG CARD
#     tools/package/card_ios17.sh apply   PKG CARD --approved ios-ios17-boot
#     tools/package/card_ios17.sh verify  CARD
#     tools/package/card_ios17.sh restore CARD --approved ios-ios17-boot
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
export APPROVAL=ios-ios17-boot
export RECORD="${RECORD:-$HOME/ios17-record.txt}"
export STASH_NAME=_ios17_stash
exec "$here/card_xnu.sh" "$@"
