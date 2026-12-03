#!/bin/sh
# locationd and the Bluetooth daemon it waits for, from a saved run's kernel.log and the mounted system volume.
# Reads files only; writes RUN/locationd-report.txt. Runs proc_wait_report.sh first (ROUNDS default last:8).
#
#   tools/emu/locationd_report.sh out/emu/<run>
#
# Sections: every locationd thread (waits, rounds, whole frames resolved); the four frames of the thread that holds the
# others and the two main+ offsets against locationd's own segments; bluetoothd's crashes (whole groups, resolved) and
# where 1201 comes from in its binary; whether the guest had a Bluetooth controller at all.
# Environment: ROUNDS, SYS (default /tmp/switch-system), A2S, DSC.
set -u
RUN=${1:?usage: locationd_report.sh RUN_DIR}
LOG=$RUN/kernel.log
OUT=$RUN/locationd-report.txt
A2S=${A2S:-$HOME/Library/Caches/switch-ios/symbols/21H461-arm64.a2s}
DSC=${DSC:-/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64}
SYS=${SYS:-/tmp/switch-system}
PROC=locationd
PR="python3 -m tools.emu.proc_rounds"
. "$(dirname "$0")/resolve_frames.sh"

sh "$(dirname "$0")/proc_wait_report.sh" "$RUN" auto lsd 190 >/dev/null 2>&1
echo "proc-wait-report.txt written"

LD=$(find "$SYS" -name locationd -type f 2>/dev/null | head -1)
BT=$(find "$SYS" -name bluetoothd -type f 2>/dev/null | head -1)
KEYS=${KEYS:-"0x1b7a72bbc 0x1b7a731c0 0x1b7a726d8 0x1b7a70c30"}
OFFSETS=${OFFSETS:-"0x19743c0 0x8791ec"}
PORT=${PORT:-0x8842a9a3211f1a17}

{
  echo "== locationd: rounds that read it, pids, which thread waits for which thread"
  $PR "$LOG" --rounds-of locationd
  $PR "$LOG" --mentions locationd
  $PR "$LOG" --waits locationd

  for tid in $($PR "$LOG" --tids locationd); do
    echo; echo "== locationd thread $tid by round"
    $PR "$LOG" "$tid"
    echo "-- whole frames of $tid, resolved (main+ against locationd, see the segment check below)"
    $PR "$LOG" "$tid" --addresses | resolve locationd
  done

  echo; echo "== the frames of the thread that the others wait for (cache addresses): symbol, then 24 instructions around each"
  for a in $KEYS; do
    echo "-- $a: $(ipsw dyld a2s "$DSC" "$a" --cache "$A2S" -i 2>&1 | tail -1)"
    ipsw dyld disass "$DSC" --cache "$A2S" -a "$(printf '0x%x' $((a - 64)))" -c 24 2>&1 | head -30
  done

  echo; echo "== main+ offsets against locationd: ${LD:-locationd not found under $SYS}"
  if [ -n "$LD" ]; then
    ls -l "$LD"
    xcrun llvm-objdump --macho --private-headers "$LD" 2>&1 | grep -E 'segname|vmaddr|vmsize' | paste - - - | head -12
    for o in $OFFSETS; do
      at=$((0x100000000 + o))
      printf -- '-- main+%s = 0x%x if the executable is at 0x100000000: ' "$o" "$at"
      nm -n "$LD" 2>/dev/null | awk -v a="$(printf '%016x' $at)" '$1 <= a {last=$0} END {print (last ? last : "no symbol at or below it")}'
    done
    echo "-- the executable's last segment ends at the vmaddr + vmsize above: an offset beyond it is not in locationd's own image"
    echo "-- images locationd loads (its own list, in load order)"
    xcrun llvm-objdump --macho --dylibs-used "$LD" 2>&1 | head -60
    echo "-- location bundles and other loadable images under the volume (size, path)"
    find "$SYS" \( -path '*LocationBundles*' -o -path '*Location*bundle*' \) -type f -size +16k 2>/dev/null | head -60 | while read -r f; do echo "$(wc -c < "$f") $f"; done
  fi

  echo; echo "== bluetoothd in the log: pids, crashes, reason 1201"
  $PR "$LOG" --mentions bluetoothd
  $PR "$LOG" --crashes bluetoothd
  $PR "$LOG" --records SwitchCrash --match 1201
  echo "-- bluetoothd crash frames, whole, resolved"
  $PR "$LOG" --crashes bluetoothd --addresses | resolve bluetoothd
  grep -a -o 'Bluetooth fatal error[^;]\{0,80\}' "$LOG" | sort | uniq -c | head

  echo; echo "== the port locationd's thread waits on (${PORT}) and launchd, which holds its receive right in a message"
  $PR "$LOG" --mentions launchd
  grep -a -o ".\{0,160\}${PORT}.\{0,240\}" "$LOG" | sort -u | head -12
  echo "-- records that name launchd[1], whole"
  $PR "$LOG" --records SwitchProc --match 'launchd[1]'
  $PR "$LOG" --records SwitchStall --match 'launchd[1]'

  echo; echo "== where 1201 and the fatal error come from in bluetoothd: ${BT:-bluetoothd not found under $SYS}"
  if [ -n "$BT" ]; then
    strings -a "$BT" | grep -i 'fatal error\|com.apple.uart.bluetooth\|BT_HCI_TRANSPORT\|H4BC\|btwake' | sort -u | head -20
    echo "-- uses of 1201 (0x4b1) with 10 instructions before and 4 after"
    xcrun llvm-objdump -d --macho --no-show-raw-insn "$BT" 2>/dev/null | grep -n -B10 -A4 '#0x4b1\b' | head -120
  fi

  echo; echo "== did this guest have a Bluetooth controller? (Erista has no features; the Bluetooth driver starts only with WIRELESS)"
  grep -a -c 'SwitchBluetooth' "$LOG" | sed 's/^/log lines naming SwitchBluetooth: /'
  grep -a -o 'SwitchBluetooth[^;]\{0,80\}\|com.apple.uart.bluetooth[^;]\{0,60\}' "$LOG" | sort | uniq -c | head
  grep -a -o 'audiomxd stays disabled[^;]\{0,60\}' "$LOG" | head -2
  grep -a -o 'BlueTool[^;]\{0,60\}' "$LOG" | sort | uniq -c | head
  grep -a -o 'features[ =:]*0x[0-9a-f]*' "$LOG" | sort | uniq -c | head -4
} 2>&1 | tee "$OUT"
echo "written to $OUT"
