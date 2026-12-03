#!/bin/sh
# One report from a saved run's kernel.log, for the wait SwitchProc found: the processes by round, rounds 8 to 10, one
# thread's lines, its frames resolved, any crash line, and SpringBoard's stall lines. Reads files only.
#
#   tools/emu/proc_wait_report.sh out/emu/<run> [thread id, default 0x338] [binary of the thread's process, default lsd]
#
# Needs ipsw and the symbol cache for the dsc frames; without them those are listed unresolved.
set -u
RUN=${1:?usage: proc_wait_report.sh RUN_DIR [THREAD] [PROCESS]}
TID=${2:-0x338}
PROC=${3:-lsd}
LOG=$RUN/kernel.log
OUT=$RUN/proc-wait-report.txt
A2S=${A2S:-$HOME/Library/Caches/switch-ios/symbols/21H461-arm64.a2s}
DSC=${DSC:-/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64}
SYS=${SYS:-/tmp/switch-system}
PR="python3 -m tools.emu.proc_rounds"

{
  echo "== processes, rounds and cut lines"
  $PR "$LOG"
  echo; echo "== rounds 8 to 10"
  $PR "$LOG" --rounds 8:10 | cut -c1-700
  echo; echo "== thread $TID"
  $PR "$LOG" "$TID"
  echo; echo "== frames of thread $TID (dsc: cache symbol; main: image offset and nearest symbol of $PROC)"
  $PR "$LOG" "$TID" | grep -o 'dsc 0x[0-9a-f]*' | sort -u | while read -r _ addr; do
    if command -v ipsw >/dev/null 2>&1 && [ -f "$A2S" ]; then
      printf '%s  ' "$addr"; ipsw dyld a2s "$DSC" "$addr" --cache "$A2S" -i 2>&1 | tail -1
    else
      echo "$addr  (no ipsw or symbol cache here)"
    fi
  done
  BIN=$(find "$SYS" -name "$PROC" -type f 2>/dev/null | head -1)
  $PR "$LOG" "$TID" | grep -o 'main+0x[0-9a-f]*' | sort -u | while read -r m; do
    off=${m#main+}
    if [ -n "$BIN" ] && command -v nm >/dev/null 2>&1; then
      at=$(printf '%016x' $((0x100000000 + off)))
      printf '%s  ' "$m"; nm -n "$BIN" | awk -v a="$at" '$1 <= a' | tail -1
    else
      echo "$m  (no $PROC binary under $SYS)"
    fi
  done
  echo; echo "== crash and CPU limit lines"
  grep -a -o 'SwitchCrash: [^S]*' "$LOG" | head -40
  grep -a -o 'SwitchCPU[^S]*' "$LOG" | head -20
  echo; echo "== SpringBoard main thread stall lines"
  grep -a -o 'SwitchStall: SpringBoard\[[0-9]*\] main thread[^S]\{0,220\}' "$LOG" | head -60
} 2>&1 | tee "$OUT"
echo "written to $OUT"
