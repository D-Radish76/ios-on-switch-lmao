#!/bin/sh
# One report from a saved run's kernel.log, for the waits SwitchProc and SwitchStall found: the processes by round,
# the last rounds (ROUNDS, default last:8; 14:21 works), every plugin wrapper pid, chosen threads with frames resolved,
# every record that names installcoordinat, every crash and CPU limit record in full, and SpringBoard's main thread records after a given uptime in full. Reads files only.
#
#   tools/emu/proc_wait_report.sh out/emu/<run> [thread ids, or auto (default): the process's longest waiters and busiest threads] [process binary, default lsd] [uptime, default 190] [frame to follow, default main+0x81e90]
# Environment: ROUNDS (default last:8), SYS, A2S, DSC. Leaves the saved run alone and writes only the report.
#
# Needs ipsw and the symbol cache for dsc frames; without them those are listed unresolved.
set -u
RUN=${1:?usage: proc_wait_report.sh RUN_DIR [THREADS] [PROCESS] [SINCE] [FRAME]}
TIDS=${2:-auto}
PROC=${3:-lsd}
SINCE=${4:-190}
LOG=$RUN/kernel.log
OUT=$RUN/proc-wait-report.txt
A2S=${A2S:-$HOME/Library/Caches/switch-ios/symbols/21H461-arm64.a2s}
DSC=${DSC:-/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64}
SYS=${SYS:-/tmp/switch-system}
PR="python3 -m tools.emu.proc_rounds"
if [ "$TIDS" = auto ]; then TIDS=$($PR "$LOG" --threads "$PROC"); echo "threads taken from the log: $TIDS"; fi
FRAME=${5:-main+0x81e90}
ROUNDS=${ROUNDS:-last:8}

. "$(dirname "$0")/resolve_frames.sh"

{
  echo "== run verdict (gui.json, points.json, files, hashes of the kernel files in the run)"
  ls -l "$RUN" | head -40
  for f in gui.json points.json; do echo "-- $f"; [ -f "$RUN/$f" ] && head -60 "$RUN/$f" || echo "(no $f)"; done
  (cd "$RUN" && for f in kernel* *.macho *.bin; do [ -f "$f" ] && shasum -a 256 "$f"; done) 2>/dev/null
  echo "-- Boot Complete and exit lines"
  grep -a -o 'System Boot Complete[^[]\{0,60\}\|Early boot complete[^[]\{0,60\}' "$LOG" | sort | uniq -c | head
  grep -a -o 'panic(cpu [^\n]\{0,100\}' "$LOG" | head -3

  echo; echo "== processes, rounds and cut lines"
  $PR "$LOG"
  echo; echo "== rounds $ROUNDS, whole records"
  $PR "$LOG" --rounds "$ROUNDS"
  WRAPPERS="$($PR "$LOG" --pids migrat)"
  WRAPBIN=$(find "$SYS" -type f \( -name migrationpluginwrapper -o -name 'com.apple.migrationpluginwrapper' -o -name '*migrationplugin*' \) 2>/dev/null | head -3)
  echo "wrapper binary search under $SYS (names migrationpluginwrapper, com.apple.migrationpluginwrapper, *migrationplugin*): ${WRAPBIN:-nothing found}"
  [ -n "$WRAPBIN" ] && ls -l $WRAPBIN
  echo; echo "== plugin wrapper pids: $WRAPPERS"
  for pid in $WRAPPERS; do
    echo; echo "== wrapper [$pid]: every record of rounds $ROUNDS"
    $PR "$LOG" --rounds "$ROUNDS" --match "[$pid]"
    echo "-- whole frames of wrapper [$pid] (main+ means within 256 MB above the main executable's header: a plug-in loaded after it can be there, so a main+ offset past the end of $WRAPBIN is not in it)"
    $PR "$LOG" --rounds "$ROUNDS" --match "[$pid]" --addresses | resolve '*migrationplugin*'
    echo "-- crashes of [$pid]"
    $PR "$LOG" --crashes "[$pid]"
  done
  for tid in $(echo "$TIDS" | tr ',' ' '); do
    echo; echo "== thread $tid by round"
    $PR "$LOG" "$tid"
    echo "-- whole frames of thread $tid (an address cut by the line's end is left out)"
    $PR "$LOG" "$tid" --addresses | resolve
  done
  for name in datami backboardd; do
    for pid in $($PR "$LOG" --pids "$name"); do
      echo; echo "== $name [$pid]: every record of rounds $ROUNDS (pid search: the kernel's name is com.apple.datami for the long one)"
      $PR "$LOG" --rounds "$ROUNDS" --match "[$pid]"
    done
  done
  echo; echo "== locationd (watched): the rounds that read it (one early, then from 350 s), the pids, the records"
  $PR "$LOG" --rounds-of locationd
  $PR "$LOG" --mentions locationd
  $PR "$LOG" --records 'SwitchProc: ' --match 'locationd['
  echo "-- SwitchProc lines written in all (the total is 600, of which 240 are kept for the rounds after the twelfth)"
  $PR "$LOG" --records 'SwitchProc: ' | head -1
  echo; echo "== every SwitchProc record that names installcoordinat (file order is round order)"
  $PR "$LOG" --records 'SwitchProc: ' --match installcoordinat
  echo; echo "== SwitchCrash: one group per crash (the pc, lr, register and frame lines have no pid; they follow their header)"
  $PR "$LOG" --crashes
  echo "-- by process"
  $PR "$LOG" --crashes | grep -v 'more user frames' | sed -n 's/^SwitchCrash: \([^[]*\)\[.*/\1/p' | sort | uniq -c | sort -rn
  echo "-- iconservicesagent: whole addresses of every crash group, resolved"
  $PR "$LOG" --crashes iconservices --addresses | resolve iconservicesagent
  echo; echo "== SwitchCPU records"
  $PR "$LOG" --records SwitchCPU
  echo; echo "== SpringBoard main thread records since ${SINCE} s, whole (wait chain, reply port, frames)"
  $PR "$LOG" --records 'SwitchStall: SpringBoard' --since "$SINCE"
  echo "-- whole frames of those records"
  $PR "$LOG" --records 'SwitchStall: SpringBoard' --since "$SINCE" --addresses | resolve
  echo; echo "== who holds $FRAME by round, with SpringBoard's waits (backboardd's migration call, by default)"
  $PR "$LOG" --follow "$FRAME"
  echo; echo "== static: backboardd's -[BKSystemShellSentinel dataMigratorDidComplete], and why it is not found if it is not"
  BBD=$(find "$SYS" -name backboardd -type f 2>/dev/null | head -1)
  echo "search root $SYS exists: $([ -d "$SYS" ] && echo yes || echo no); backboardd: ${BBD:-none}"
  echo "xcrun: $(command -v xcrun || echo none); llvm-objdump: $(xcrun -f llvm-objdump 2>&1 | tail -1)"
  if [ -n "$BBD" ]; then
    file "$BBD" | head -2
    META=$(xcrun llvm-objdump --macho --objc-meta-data "$BBD" 2>&1)
    echo "objc metadata lines: $(echo "$META" | wc -l); mentions of dataMigratorDidComplete: $(echo "$META" | grep -c dataMigratorDidComplete); of BKSystemShellSentinel: $(echo "$META" | grep -c BKSystemShellSentinel)"
    echo "$META" | grep -B1 -A3 dataMigratorDidComplete | head -12
    echo "nm: $(nm "$BBD" 2>/dev/null | grep -c dataMigratorDidComplete) matches; strings: $(strings -a "$BBD" | grep -c dataMigratorDidComplete) matches"
    IMP=$(echo "$META" | grep -A3 'dataMigratorDidComplete' | grep -o 'imp 0x[0-9a-f]*' | head -1 | cut -d' ' -f2)
    if [ -n "${IMP:-}" ]; then
      xcrun llvm-objdump -d --no-show-raw-insn --start-address="$IMP" --stop-address=$((IMP + 0x180)) "$BBD" | head -120
    else
      echo "(no imp address: the method name is not in the metadata dump above)"
    fi
    echo "-- the block that holds 0x100022a48, from its start 0x1000229e4 (the address was an instruction inside it, or a function start: read it before calling it a call site)"
    xcrun llvm-objdump -d --no-show-raw-insn --start-address=0x1000229e4 --stop-address=0x100022ac0 "$BBD" | head -80
    echo "-- the symbol at or before 0x100022a48"
    nm -n "$BBD" | awk '$1 <= "0000000100022a48"' | tail -1
  fi
} 2>&1 | tee "$OUT"
echo "written to $OUT"
