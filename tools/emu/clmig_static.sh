#!/bin/sh
# Static read of the Core Location migration call: who the NSXPC connection goes to, with which selector, and what the
# completion block does. Reads files only; writes clmig-static.txt in the current directory (or in RUN when given).
#
#   tools/emu/clmig_static.sh [RUN_DIR]
#
# Environment: ADDRS (cache addresses to read, default the six from the 23:27 JST report), SYS, A2S, DSC.
# Needs ipsw, the symbol cache and the mounted system volume. Whatever cannot run prints why and the rest goes on.
set -u
OUT=${1:-.}/clmig-static.txt
A2S=${A2S:-$HOME/Library/Caches/switch-ios/symbols/21H461-arm64.a2s}
DSC=${DSC:-/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64}
SYS=${SYS:-/tmp/switch-system}
ADDRS=${ADDRS:-"0x1943c5f14 0x19448dc00 0x19448b480 0x19448e600 0x19448b4a0 0x1943c612c"}
MIG=$SYS/System/Library/DataClassMigrators/CoreLocationMigrator.migrator/CoreLocationMigrator
LD=$(find "$SYS" -name locationd -type f 2>/dev/null | head -1)

sym() { ipsw dyld a2s "$DSC" "$1" --cache "$A2S" -i 2>&1 | tail -1; }
dis() { ipsw dyld disass "$DSC" --cache "$A2S" -a "$1" -c "$2" 2>&1; }

{
  echo "== CoreLocationMigrator: the call and the load-offset check"
  xcrun llvm-objdump -d --macho --no-show-raw-insn --start-address=0x3dd0 --stop-address=0x3e30 "$MIG" 2>&1 | head -40
  echo "frame main+0x3bfe0c minus the return address 0x3e0c (the instruction after the bl at 0x3e08):"
  printf '  delta 0x%x, remainder modulo the 16 KiB page 0x%x\n' $((0x3bfe0c - 0x3e0c)) $(((0x3bfe0c - 0x3e0c) % 0x4000))
  echo "-- segments of the migrator (vmaddr, size): the delta is the load address only if the image's own base is 0"
  xcrun llvm-objdump --macho --private-headers "$MIG" 2>&1 | grep -A2 'segname' | grep -E 'segname|vmaddr|vmsize' | head -24

  for a in $ADDRS; do
    echo; echo "== $a: $(sym "$a")"
    dis "$a" 60 | head -80
  done

  echo; echo "== func_1943c5f14 whole (140 instructions), then every bl target named"
  dis 0x1943c5f14 140 > /tmp/clmig-func.s
  cat /tmp/clmig-func.s | head -160
  grep -o 'bl[[:space:]]*0x[0-9a-f]*' /tmp/clmig-func.s | awk '{print $2}' | sort -u | while read -r t; do
    echo "  $t  $(sym "$t")"
  done
  echo "-- lines that name a selector, a string or a Mach service"
  grep -i 'MachService\|initWith\|setRemoteObjectInterface\|interfaceWithProtocol\|synchronousRemote\|remoteObjectProxy\|com\.apple' /tmp/clmig-func.s | head -30

  echo; echo "== strings in the cache that name the services"
  for s in com.apple.locationd.synchronous com.apple.locationd.registration com.apple.locationd.spi; do
    echo "-- $s"; ipsw dyld str "$DSC" "$s" 2>&1 | head -6
  done

  echo; echo "== locationd: ${LD:-not found}"
  if [ -n "$LD" ]; then
    META=$(xcrun llvm-objdump --macho --objc-meta-data "$LD" 2>&1)
    echo "objc metadata lines: $(echo "$META" | wc -l)"
    echo "-- selectors and classes that mention migration, synchronous or registration"
    echo "$META" | grep -i 'igrat\|synchronous\|registration' | sort -u | head -40
    echo "-- the strings that name the services"
    strings -a "$LD" | grep 'com\.apple\.locationd\.\(spi\|synchronous\|registration\)' | sort -u
    echo "-- LaunchDaemon plist"
    plutil -p "$SYS"/System/Library/LaunchDaemons/com.apple.locationd.plist 2>/dev/null | head -80
  fi
} 2>&1 | tee "$OUT"
echo "written to $OUT"
