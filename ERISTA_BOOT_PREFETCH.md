# Erista: the boot prefetch list

Written 2026-12-15, updated 2026-12-16. Source reading and host tests only. Nothing here runs on a device, writes a card or changes a board.

## What it is

`SwitchCryptex.cpp` pages the cryptex volumes' files in as large runs while a boot starts, instead of one 4 KiB read at a
time. The list of runs is recorded by one boot and replayed by the next. It sits at `/private/preboot/Switch-Staging/<System
cryptex image>.boot-prefetch` on the Preboot volume (`044-76034-038.dmg` for 21H461). The format is `SWCHPF02`: a 96 byte
header (the two cryptex images' size, file id and mtime, the run count, an FNV-1a 64 of the runs) and 16 byte runs.

A recording boot keeps its reads only if System Boot Complete comes within the window after the cryptex mounts, and the
list is saved 5 s after it. The window was fixed at 180 s, which suits the OLED boards (110 to 135 s). The emulator's Boot
Complete is at 491.8 s and the Erista has not reached one, so neither could write a list.

## switch-prefetch-window

`switch-prefetch-window=<seconds>` sets the window. It takes 180 to 7200 and defaults to 180. Any other value (0, 179, 7201,
a negative number, a number past 32 bits) is refused, the window stays 180 and the kernel log says
`SwitchBootPrefetch: switch-prefetch-window=<value> refused`. The value is read into 64 bits so nothing is truncated into
range. The log of a recording boot keeps its 65536 entries (2 MiB) whatever the window is (next section). Without the boot-arg every board and both XNU trees behave as before.
`cryptex_map_test` pins the range and the keep rule, `cryptex_source_test` pins the driver's use of them.

## Recording and replaying on the emulator

The emulator's time follows instructions, so it shows whether a list is recorded, accepted and replayed, and says nothing
about speed. The recording boot needs about 600 guest seconds (`--hold 600`, about 27 minutes of wall time).

1. `bazel run //tools/emu:check -- --kind=ios17 --board=erista --until gui --hold 600 --timeout 7200 --bootargs "switch-no-gpu switch-prefetch-window=900"`.
2. In `kernel.log`: `the window is 900 s`, `no list to replay (none saved); this boot records one`, and after Boot Complete
   `recorded N runs (X MiB) of F cryptex files`. `no System Boot Complete 900 s after the mounts` means the boot was too slow.
3. The card is opened with `snapshot=on` unless `--keep-card` is given, so the list is gone when QEMU exits. With
   `--keep-card` (any of `boot`, `check`) the run's writes go to `card-overlay.qcow2` in the run directory, a qcow2
   backed by the run's `card.vmdk`, which QEMU opens read only as a backing file. It needs `qemu-img` on the Mac
   (`brew install qemu`, or `--qemu-img PATH`): the pinned tegra_qemu is built without tools. After `qemu-img info`
   shows a qcow2 over exactly this card's VMDK at the card's size, `keep.json` records the descriptor's hash and every
   backing file's size and mtime, and the run's end checks them again and prints a warning if one changed. The overlay
   and `keep.json` stay after a normal end, after a kill and after a QEMU crash; a run directory that holds either is
   refused, with or without the flag, before its card is rebuilt.
4. After QEMU has ended, `bazel run //tools/emu:prefetch_extract -- out/emu/<run>` takes the list out. It refuses while
   `keep.json` names a live QEMU or `lsof` shows the overlay open, and `qemu-img` opens the overlay with its image lock, so
   a QEMU that still holds it makes the read fail. It runs `qemu-img check` (no repair), converts the iOS partition to a
   sparse raw copy, attaches the copy with `hdiutil attach -nomount -readonly`, checks the disk's `BusProtocol` is `Disk
   Image`, takes the one Preboot volume of the container whose store is on the copy, mounts it with `diskutil mount
   readOnly`, copies `Switch-Staging/*.boot-prefetch` to `<run>/prefetch-extract/`, unmounts, detaches and deletes the
   raw copy. It prints each list's runs, files, MiB and whether the checksum matches. The overlay is never written and
   no existing copy is replaced. A copy of the iOS partition alone is attached with no partition map; if `hdiutil`
   does not present that as an APFS container, this step fails and says so, and nothing else is changed.

5. The replay boot is `... check --kind=ios17 --board=erista --until gui --hold 300 --timeout 7200 --out out/emu/<second>
   --continue-card out/emu/<first> --package <the first run's package>`. It makes a new overlay backed by the first
   run's overlay, which is not written (its size and mtime are checked again at the end), and boots that card: the same
   kernel, boot files and bootargs, so `--bootargs` is refused, and `--sd` is not used. The first run must have ended,
   have an unchanged base and pass `qemu-img check`; a run that was itself a continuation cannot be continued. In
   `kernel.log` the replay shows as `SwitchBootPrefetch: N MiB of the cryptexes' files ... in X of Y runs`, no missing
   file and no `saved for other cryptex images`. `prefetch_extract` also works on the second run.

## When the log is full

The recording log has 65536 entries. On the XNU side (`switch_cluster_record`, identical in both trees) every read of a
cryptex file takes the next slot by an atomic increment, and a slot at or past the capacity is not written. The
increment goes on, so the count is true. `saveRecording()` then keeps `min(count, 65536)` entries and the kernel log says
`recorded ... (K of N reads not kept ...)` with `K` the reads past the cap plus those whose vnode was gone. So a 900 s
window does not grow memory or fail; it keeps the first 65536 reads in time order and loses the later ones. Whether a
900 s emulator boot reaches the cap is unknown until `grep "not kept" kernel.log` on a run. If `N` is above 65536 the
list is a prefix of the boot, which is the part a next boot needs soonest. The cap is not raised without that number.
The record function is the same text in both trees. No host test reads `vfs_cluster.c`, so that half is read, not pinned.

## Moving a list to the card (design, not built)

The emulator's iOS partition maps onto the install image that `bazel run //:image` makes, which `image_to_card --direct`
writes to the card. If the card was written from the same image, the two cryptex DMGs have the same size, file id and
mtime on both, and the list's key matches as it is.

Identity, from the strongest check down. The kernel makes the last one itself on every boot.

| Check | Where | Meaning |
| --- | --- | --- |
| SHA-256 of each cryptex DMG equal | Mac, the card's Preboot mounted read only against the install image | the runs' file ids (inside the cryptex volumes) mean the same files |
| size, file id and mtime (ns) equal | Mac, the same two mounts | the list can be copied unchanged |
| the header's key equals the card's images | kernel, `switchListRefusal` | otherwise `saved for other cryptex images` and a recording boot |

When the hashes are equal and the outer file id or mtime differ (the card was written from another build of the same
image), a Mac tool may rewrite the two keys to the card's values and recompute nothing else: the checksum covers the runs
only. A key wrongly rewritten costs wasted reads, because the volumes are read only, a missing file is counted, a run past
a file's end is cut, and the list is capped at 768 MiB and dropped after a boot that read half as much again outside it.

A tool must refuse when any of these holds: a DMG is missing on either side; sizes or hashes differ; the list's magic,
version or checksum is wrong, or it holds no run or more than 262144; the list's own key is not the emulator image's (it
was recorded for other images); the card volume is not APFS, external, removable, with its container's one physical store
on the card's disk and the Preboot role (the gates of `read_run_logs.sh`); the card is not the one named; the volume
mounted writable. The write to the card is a separate step and needs the owner's separate written word.

## Reading the card without writing

`tools/package/read_run_logs.sh inventory diskNsM --card diskN --role Data|Preboot` answers two questions `read` cannot:
is there a Launch Services database on Data, and is there a `.boot-prefetch` on Preboot. It runs the same checks as
`read` (APFS, not a snapshot, external, removable, one physical store on the card's disk, that disk not a disk image),
and `--role` must be a role the volume lists: a Data volume with `--role Preboot`, or the reverse, is refused before any
mount. The volume is mounted with `diskutil mount readOnly`, must report not writable, and is unmounted on every exit.

Data lists `*.csstore` and paths with `LaunchServices` or `com.apple.lsd`. Preboot lists `*.boot-prefetch`, everything
under `Switch-Staging` and `*.dmg` under a `cryptex` path. Each row is size, inode, mtime with fractions and the path
(the inode is the file id the list's key holds). Nothing is copied or changed. `find`'s own errors are kept apart from
"no match": a search that could not enter a folder prints what it found, says `INCOMPLETE` with the first errors and exits
3, and never prints `no matching file`. A mount that hides root-owned folders from the Mac user shows up this way; run it
with `sudo`. A complete search with nothing found prints `no matching file (<role> search complete)`.

## What an emulator run can settle

It settles function: the window is read, a list is recorded, saved, accepted by the next boot and replayed, with the
checksum and key checks passing. It does not settle speed, because the clock is the instruction count. A boot time from
it is not a gain on the device. A list that records and replays fine leaves the Launch Services wait and the record loss
after 124 s where they were: those are separate problems. Moving a list to the device, writing to APFS, a device build,
an SD update and a device boot are not part of this.

## Judging a run with a list

A replay reads more than the boot needs, so bytes read are no measure. Compare run 9 with run 8 at the same uptimes
(runs 6 to 8 give the first minute and a half): the second the SpringBoard stall begins (61.0, 63.0, 63.4 s), the SD busy
share and MiB at 32.9 and 63.2 s, and lsd's CPU at 93.6 s (4323 ms in run 8). The status file reaches 93.6 s in all three
runs, so none of this depends on the record loss after it. The prefetch's own summary line is in the kernel log, which the
card does not keep.

Without UHS the first 974 MiB take at least 42.5 s on the 48 MHz bus (measured 63 s), so a list can save about 20 s there
and nothing after. It does not touch lsd's database work.
