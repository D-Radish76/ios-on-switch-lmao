#!/bin/sh
# One report from a saved run's kernel.log, for the waits SwitchProc and SwitchStall found: the processes by round,
# rounds 8 to 10, chosen threads with their frames resolved, every record that names installcoordinat, every crash and
# CPU limit record in full, and SpringBoard's main thread records after a given uptime in full. Reads files only.
#
#   tools/emu/proc_wait_report.sh out/emu/<run> [thread ids, default 0x338,0x224] [process binary, default lsd] [uptime, default 190]
#
# Needs ipsw and the symbol cache for dsc frames; without them those are listed unresolved.
set -u
RUN=${1:?usage: proc_wait_report.sh RUN_DIR [THREADS] [PROCESS] [SINCE]}
TIDS=${2:-0x338,0x224}
PROC=${3:-lsd}
SINCE=${4:-190}
LOG=$RUN/kernel.log
OUT=$RUN/proc-wait-report.txt
A2S=${A2S:-$HOME/Library/Caches/switch-ios/symbols/21H461-arm64.a2s}
DSC=${DSC:-/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64}
SYS=${SYS:-/tmp/switch-system}
PR="python3 -m tools.emu.proc_rounds"
TMP=$(mktemp)
trap 'rm -f "$TMP"' EXIT

resolve() { # dsc and main+ addresses on stdin, one per line
  BIN=$(find "$SYS" -name "$PROC" -type f 2>/dev/null | head -1)
  sort -u | while read -r kind addr; do
    case "$kind" in
    dsc)
      if command -v ipsw >/dev/null 2>&1 && [ -f "$A2S" ]; then
        printf '  dsc %s  ' "$addr"; ipsw dyld a2s "$DSC" "$addr" --cache "$A2S" -i 2>&1 | tail -1
      else
        echo "  dsc $addr  (no ipsw or symbol cache here)"
      fi ;;
    *)
      off=${kind#main+}
      if [ -n "$BIN" ] && command -v nm >/dev/null 2>&1; then
        at=$(printf '%016x' $((0x100000000 + off)))
        printf '  %s  ' "$kind"; nm -n "$BIN" | awk -v a="$at" '$1 <= a' | tail -1
      else
        echo "  $kind  (no $PROC binary under $SYS)"
      fi ;;
    esac
  done
}

addresses() { grep -o 'dsc 0x[0-9a-f]*\|main+0x[0-9a-f]*'; }

{
  echo "== processes, rounds and cut lines"
  $PR "$LOG"
  echo; echo "== rounds 8 to 10, whole records"
  $PR "$LOG" --rounds 8:10
  for tid in $(echo "$TIDS" | tr ',' ' '); do
    echo; echo "== thread $tid by round"
    $PR "$LOG" "$tid" | tee "$TMP"
    echo "-- frames of thread $tid"
    addresses < "$TMP" | resolve
  done
  echo; echo "== every SwitchProc record that names installcoordinat (file order is round order)"
  $PR "$LOG" --records 'SwitchProc: ' --match installcoordinat
  echo; echo "== SwitchCrash records: all, then those naming [127]"
  $PR "$LOG" --records SwitchCrash
  $PR "$LOG" --records SwitchCrash --match '[127]'
  echo; echo "== SwitchCPU records"
  $PR "$LOG" --records SwitchCPU
  echo; echo "== SpringBoard main thread records since ${SINCE} s, whole (wait chain, reply port, frames)"
  $PR "$LOG" --records 'SwitchStall: SpringBoard' --since "$SINCE" | tee "$TMP"
  echo "-- frames of those records"
  addresses < "$TMP" | resolve
} 2>&1 | tee "$OUT"
echo "written to $OUT"
