# The status file

Why: after direct scan starts, the strip is no longer on screen (`ERISTA_IOS17_DIRECT_BOOT.md`, "Userspace status strip"), and the card's unified log stays almost empty. The debug kernel can keep the strip's pages on the Data volume instead, for a Mac to read after a hand power off.

Host tests only. No kernel build, no Bazel, no emulator run, and no boot has written one of these files yet. A boot that writes to the real Data volume needs the owner's separate approval.

## When it runs

All three must hold, or `SwitchSave` does nothing and opens no file:

1. A debug kernel. `save.c` is inside `#if DEVELOPMENT || DEBUG`, so a release kernel does not contain it.
2. The boot-arg `switch-status-file=1`. Only `//boot:erista_ios17_boot` can carry it, and only when built with `--//boot:erista_ios17_status_file=true`. Without that flag the word is not in the line, and `ios17_boot_build.sh` and `ios17_mac_all.sh` fail if it is.
3. The device tree's board row is `erista` (`switch_board_by_compatible`, the check `switch_idle_board()` uses). An OLED or an unknown board logs one line and stays off.

The hooks are in `status.c` and `stall.c`, which exist only in debug kernels. Nothing in display, EMC, PTSA, the GPU or the RTC changes, and `STATUS_MARKS` stays 0.

## Panics

`kern_exec.c` already panics when the offline Data mount fails (`offline scratch Data mount failed`). That is old code and stays as it is. The new call, `switch_save_data_mounted()`, comes after it and only sets a flag.

`save.c` has no `panic(` or `assert(`. A failed open, write, fsync or close is counted and tried again later, and five in a row end the writes for that boot. A host test reads the source for both.

## Layout

Two files, `/private/var/Switch/status-0.bin` and `status-1.bin`, of 128 slots of 8 KiB (1 MiB each). `read_run_logs.sh` already copies `Switch/`.

Each slot is one record: a 256 byte header and a text body. The header holds the magic, a record number, the slot, the reason, the boot number, the Boot UUID, the Kernel UUID, uptime in ms (no RTC), the System Boot Complete time, a CRC-32 of the whole slot, and the writer's counters (below). The body is the three strip pages as shown, every process name with its exits and crashes, every fault signature with PC, LR, FAR, ESR and slide, the crash and exit totals the tables could not hold, and the last five `SwitchStall` lines.

Header offsets (little endian, from `struct switch_save_header`): magic 0, version 8, header bytes 12, record number 16, slot 20, body bytes 24, reason 28, boot number 32, flags 36, uptime ms 40 (u64), publish ms 48 (u64), Boot Complete ms 56 (u64), CRC 64, looks 68, then eight writer counters from 72 (requests, ok, failed, shorts, event writes, ring wraps, dropped, failures in a row), last errno 104, last fsync 108, last stage 112, longest I/O ms 116, last I/O ms 120, retry ms 124, Boot UUID 128, Kernel UUID 168.

A record carries the counters of the writer before it, so its I/O times belong to the request before its own. Uptime minus publish is how late the writer built it.

A record is whole in its slot. A write cut by power loss spoils that slot's CRC and no other, and the reader skips it.

Slots 0 to 3 are written once and never again: the first record, the first crash, the first exit of backboardd or SpringBoard, and System Boot Complete. Slots 4 to 127 are a ring, oldest first. A long boot keeps its early records.

A boot reads both files' first slot, takes the one with the lower boot number, truncates it and numbers the boot one above the other. The two newest boots survive.

## Writing

- The crash and exit hooks set a bit in one atomic word and return. They take no lock and do no I/O.
- The strip's look (every 2 s) copies its pages under a leaf spin lock that nothing nests in, then calls the writer's thread call (`THREAD_CALL_PRIORITY_LOW`, `THREAD_CALL_OPTIONS_ONCE`, as `SwitchNVRAM` does). The look never waits for it.
- Only the writer does file I/O, with no lock held: `vnode_open`, `vn_rdwr` with `IO_UNIT`, `VNOP_FSYNC`, `vnode_close`.
- Nothing is written before `switch_save_data_mounted()` has run.
- A periodic record every 30 s. A crash or exit record at least 5 s after the last one, at most 64 a boot. A burst folds into the next record. The total stops at 4096.
- A failed request is retried no sooner than 10 s later.

## Writer or kernel

Each record carries the writer's counters as they stood before it: requests, successes, failures, short writes, events written and dropped, failures in a row, last errno and the stage it came from (read, open, write, fsync, close), the fsync result, the last and longest I/O time, and the time to the next retry. The Mac tool prints them from the newest record.

A writer that never returns from I/O cannot write that fact itself. Every 30 s the look logs a `SwitchStatusFile:` line to the unified log with the same counters and either `writer idle` or `writer in I/O for N ms`. Because the writer is its own thread call, the look, the stall reports and the rest of the boot go on.

So a file that stops growing while the log line still comes means the writer or the volume stopped. No file and no log line means the kernel stopped or the log did not flush.

## Reading it

    tools/package/read_status_file.py OUT_DIR/Switch
    tools/package/read_status_file.py OUT_DIR/Switch --body first-crash
    tools/package/log_activity.py DECODED_LOG.csv --stop 95.1

It lists each file's records by uptime, names every slot that failed its check, flags more than one boot in a file and missing record numbers, and prints the writer counters. `--body` takes `first`, `first-crash`, `first-exit`, `boot-complete`, a record number or `all`.

`log_activity.py` reads the decoded card log (CSV or JSON lines): records per 10 s, what is left after the last status record, the `SwitchStatusFile:` lines and their gaps. The card's clock is not wall time, so it counts from the first record and anchors on the first `SwitchStall` line.

## Run 6 steps

Three separate approvals. Nothing below has been run; the owner's written word comes first for each.

1. Build, word `ios-ios17-build`. Reads and builds only, writes no card:

       RECORD=~/ios17-record-6.txt tools/package/ios17_boot_build.sh --approved ios-ios17-build --status-file

   Without `--status-file` the script still refuses a boot-args file that holds the word. With it, the script also needs the word exactly once, the three `SwitchSave` entry points in the kernel, `STATUS_MARKS 0`, the fan entry points, `switch-no-sd-uhs=1`, the derived Erista board table and the loader margin and slot. Expected boot-args: `-apfs_shared_datavolume switch-no-sd-uhs=1 switch-status-file=1`. Then, reading only: `dwarfdump --uuid bazel-bin/kernel/kernel.macho` (this LC_UUID is the Kernel UUID in the records) and `diff ~/ios17-record-5.txt ~/ios17-record-6.txt` (only the `bl33.bin` line may differ).

2. Card, word `ios-ios17-boot`. Writes FAT files only, no partition and no Data:

       RECORD=~/ios17-record-6.txt tools/package/card_ios17.sh update-check PKG CARD ~/ios17-record-5.txt
       RECORD=~/ios17-record-6.txt tools/package/card_ios17.sh update PKG CARD ~/ios17-record-5.txt --approved ios-ios17-boot

   `update-check` must say `replaced  switchroot/ios/bl33.bin` and `kept` for the other four. Anything else replaced: stop. After eject and re-insert: `RECORD=~/ios17-record-6.txt tools/package/card_ios17.sh verify CARD` (5 of 5) and the FAT32 fsck as in runs 4 and 5.

3. The boot, a separate written go. It writes `/private/var/Switch/status-0.bin` or `status-1.bin` (at most 1 MiB each) on the Data volume. Attended, one run, the conditions of `ERISTA_IOS17_CARD.md` ("First run"), the stop time set by the owner. The strip's first 60 s are as in run 5; a hand power off loses at most the last 30 s.

After the run, from the Mac:

    tools/package/read_run_logs.sh list
    tools/package/read_run_logs.sh read diskNsM ~/run6-logs --card diskN
    ls -la ~/run6-logs/Switch
    tools/package/read_status_file.py ~/run6-logs/Switch
    tools/package/read_status_file.py ~/run6-logs/Switch --body first-crash
    tools/package/read_status_file.py ~/run6-logs/Switch --body all > ~/run6-status-bodies.txt

What the result says: no `status-*.bin` at all means the gate, the Data mount or the first write did not happen (look at `SwitchStatusFile:` lines in the unified log and at the counters); records with `failed` above 0 give the errno and stage; a newest record far below the stop time with the log line still counting means the writer or the volume stopped, not the kernel.

## Not established

- Whether a kernel-created file lands on the live Data volume of this boot. `SwitchNVRAM` writes `nvram.bin` the same way. `ls -la OUT_DIR/Switch` on the card copy of an earlier run would show it.
- How much of the last 30 s survives a hand power off depends on APFS committing the fsync.
- Whether the first run shows which processes crash and why. The file only keeps what the exit and crash hooks already see.
