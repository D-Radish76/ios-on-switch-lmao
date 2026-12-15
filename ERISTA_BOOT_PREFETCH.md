# Erista: the boot prefetch list

Written 2026-12-15. Source reading and host tests only. Nothing here runs on a device, writes a card or changes a board.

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
range. The log of a recording boot keeps its 65536 entries (2 MiB) whatever the window is; later reads are counted and not
stored, so a long window cannot grow memory. Without the boot-arg every board and both XNU trees behave as before.
`cryptex_map_test` pins the range and the keep rule, `cryptex_source_test` pins the driver's use of them.

## Recording and replaying on the emulator

The emulator's time follows instructions, so it shows whether a list is recorded, accepted and replayed, and says nothing
about speed. The recording boot needs about 600 guest seconds (`--hold 600`, about 27 minutes of wall time).

1. `bazel run //tools/emu:check -- --kind=ios17 --board=erista --until gui --hold 600 --timeout 7200 --bootargs "switch-no-gpu switch-prefetch-window=900"`.
2. In `kernel.log`: `the window is 900 s`, `no list to replay (none saved); this boot records one`, and after Boot Complete
   `recorded N runs (X MiB) of F cryptex files`. `no System Boot Complete 900 s after the mounts` means the boot was too slow.
3. The card is opened with `snapshot=on`, so the list is gone when QEMU exits. A second boot cannot find it either. Keeping
   it needs a change to `tools/emu/machine.py` that is not made: a qcow2 overlay in the run directory, backed by the
   card's VMDK, in place of `snapshot=on`. The shared image stays read only. A second boot on the same overlay then shows
   `SwitchBootPrefetch: N MiB of the cryptexes' files ... in X of Y runs` with the read ahead used and no missing file.
4. To take the list out, `qemu-img convert -O raw overlay.qcow2 card.raw`, `hdiutil attach -imagekey
   diskimage-class=CRawDiskImage -nomount card.raw`, and mount the Preboot volume read only with `diskutil mount readOnly`.
   Only a copy of the image is touched.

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

`read_run_logs.sh read` copies logs from the Data volume and cannot answer two questions: is there a Launch Services
database (`*.csstore` on Data) and is there a `.boot-prefetch` (on Preboot, with the two DMGs' size, file id and mtime). A
read only `inventory` subcommand would take the same gates (`check_volume`, `mount_read_only`, the cleanup trap), accept
the `Data` and `Preboot` roles, and print `find` results with size, inode and mtime for `*.csstore` or for
`Switch-Staging`, copying nothing. It would be tested with `SWITCH_LOG_ROOT` like the existing script. It is not written.

## Judging a run with a list

A replay reads more than the boot needs, so bytes read are no measure. Compare run 9 with run 8 at the same uptimes
(runs 6 to 8 give the first minute and a half): the second the SpringBoard stall begins (61.0, 63.0, 63.4 s), the SD busy
share and MiB at 32.9 and 63.2 s, and lsd's CPU at 93.6 s (4323 ms in run 8). The status file reaches 93.6 s in all three
runs, so none of this depends on the record loss after it. The prefetch's own summary line is in the kernel log, which the
card does not keep.

Without UHS the first 974 MiB take at least 42.5 s on the 48 MHz bus (measured 63 s), so a list can save about 20 s there
and nothing after. It does not touch lsd's database work.
