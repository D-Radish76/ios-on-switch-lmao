#!/bin/sh
# Core Location migration, from a saved run's kernel.log and the mounted system volume. Reads files only; writes
# RUN/clmig-report.txt. Runs proc_wait_report.sh first (ROUNDS default 14:21), then:
#   - the frames of the wrapper thread that waits in _CLInternalPerformMigration, resolved, and the disassembly around
#     its Core Location frames (what the sync XPC call is: connection, service name, selector)
#   - which binaries import _CLInternalPerformMigration, and their call sites
#   - locationd in the log (pids, records, crashes) and on the volume (launchd plist, libraries, paths)
#
#   tools/emu/clmig_report.sh out/emu/<run> [wrapper thread id, default 0xc6c]
#
# Environment: ROUNDS, SYS (default /tmp/switch-system), A2S, DSC. Needs ipsw and the symbol cache for dsc frames.
set -u
RUN=${1:?usage: clmig_report.sh RUN_DIR [THREAD]}
TID=${2:-0xc6c}
LOG=$RUN/kernel.log
OUT=$RUN/clmig-report.txt
A2S=${A2S:-$HOME/Library/Caches/switch-ios/symbols/21H461-arm64.a2s}
DSC=${DSC:-/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64}
SYS=${SYS:-/tmp/switch-system}
PROC=${PROC:-migrationpluginwrapper}
PR="python3 -m tools.emu.proc_rounds"
. "$(dirname "$0")/resolve_frames.sh"

ROUNDS=${ROUNDS:-14:21} sh "$(dirname "$0")/proc_wait_report.sh" "$RUN" auto lsd 190 >/dev/null 2>&1
echo "proc-wait-report.txt written (rounds ${ROUNDS:-14:21})"

{
  echo "== thread $TID by round"
  $PR "$LOG" "$TID"
  FRAMES=$($PR "$LOG" "$TID" --addresses)
  echo "-- whole frames of $TID, resolved"
  echo "$FRAMES" | resolve '*migrationplugin*'

  echo; echo "== disassembly around each dsc frame of $TID that is Core Location or an unnamed function (30 instructions before, 10 after)"
  echo "$FRAMES" | grep '^dsc' | sort -u | while read -r _ addr; do
    name=$(ipsw dyld a2s "$DSC" "$addr" --cache "$A2S" -i 2>&1 | tail -1)
    case "$name" in
    *CoreLocation*|*CLInternal*|*func_*)
      echo "-- $addr $name"
      ipsw dyld disass "$DSC" --cache "$A2S" -a "$(printf '0x%x' $((addr - 120)))" -c 40 2>&1 | head -60 ;;
    esac
  done

  echo; echo "== which main+ image holds the wrapper frame: the offset is within 256 MB of the main header, so a loaded plug-in can be there"
  echo "$FRAMES" | grep '^main+'
  echo "-- binaries under $SYS that mention _CLInternalPerformMigration (names only; size in bytes)"
  CANDS=$(grep -rla '_CLInternalPerformMigration' "$SYS" 2>/dev/null | head -20)
  for f in $CANDS; do echo "$(wc -c < "$f") $f"; done
  for f in $CANDS; do
    echo; echo "== $f: undefined imports of it, then its call sites with 14 instructions before each"
    nm -u "$f" 2>/dev/null | grep CLInternalPerformMigration
    xcrun llvm-objdump -d --macho --no-show-raw-insn "$f" 2>/dev/null | grep -n -B14 -A3 'CLInternalPerformMigration' | head -80
    echo "-- dylibs it uses"; xcrun llvm-objdump --macho --dylibs-used "$f" 2>/dev/null | head -20
    echo "-- strings that look like services, paths or notifications"
    strings -a "$f" | grep -i 'com\.apple\.\|^/\(var\|private\|System\)\|locationd' | head -40
  done

  echo; echo "== migration plug-ins on the volume (names only)"
  find "$SYS" \( -name '*.migrator' -o -name '*igrationplugin*' -o -name '*DataMigrat*' \) 2>/dev/null | head -40

  echo; echo "== locationd in the log"
  $PR "$LOG" --mentions locationd
  $PR "$LOG" --crashes locationd
  grep -a -o 'locationd[^;]\{0,100\}' "$LOG" | sort | uniq -c | sort -rn | head -20
  echo "-- Core Location words anywhere in the log"
  grep -a -o -i '[^ ]\{0,40\}\(CoreLocation\|CLInternal\|locationd\)[^ ;]\{0,40\}' "$LOG" | sort | uniq -c | sort -rn | head -20

  echo; echo "== locationd on the volume"
  LD=$(find "$SYS" -name locationd -type f 2>/dev/null | head -1)
  echo "binary: ${LD:-not found}"
  for p in "$SYS"/System/Library/LaunchDaemons/com.apple.locationd*.plist; do
    echo "-- $p"; plutil -p "$p" 2>/dev/null | head -60 || cat "$p" | head -60
  done
  if [ -n "$LD" ]; then
    xcrun llvm-objdump --macho --dylibs-used "$LD" 2>/dev/null | head -40
    echo "-- paths and services in its strings"
    strings -a "$LD" | grep '^/\(var\|private\)\|^com\.apple\.locationd' | sort -u | head -80
  fi
} 2>&1 | tee "$OUT"
echo "written to $OUT"
