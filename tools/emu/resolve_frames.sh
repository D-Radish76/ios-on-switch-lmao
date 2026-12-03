# Sourced by the report scripts. Needs PROC, SYS, A2S and DSC set.
# resolve [binary]: dsc and main+ addresses on stdin (as proc_rounds --addresses prints them), one name or symbol each.
resolve() { # dsc and main+ addresses on stdin, one per line; $1 is the binary the main+ frames belong to (default PROCESS)
  WHICH=${1:-$PROC}
  BIN=$(find "$SYS" -name "$WHICH" -type f 2>/dev/null | head -1)
  sort -u | while read -r kind addr; do
    [ -n "$kind" ] || continue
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
        echo "  $kind  (no $WHICH binary under $SYS)"
      fi ;;
    esac
  done
}
