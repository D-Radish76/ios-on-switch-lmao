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

Header offsets (little endian, from `struct switch_save_header`): magic 0, version 8, header bytes 12, record number 16, slot 20, body bytes 24, reason 28, boot number 32, flags 36, uptime ms 40 (u64), publish ms 48 (u64), Boot Complete ms 56 (u64), CRC 64, looks 68, then eight writer counters from 72 (requests, ok, failed, shorts, event writes, ring wraps, dropped, failures in a row), last errno 104, last fsync 108, last stage 112, longest I/O ms 116, last I/O ms 120, retry ms 124, Boot UUID 128, Kernel UUID 168, then (version 2) the phase times of the last request in microseconds: wait for the writer 208, open 212, writes 216, fsync 220, close 224, writer CPU 228, run queue 232. Version 1 records (run 6) have those words zero; the reader shows them as absent.

A record carries the counters of the writer before it, so its I/O times belong to the request before its own. Uptime minus publish is how late the writer built it.

A record is whole in its slot. A write cut by power loss spoils that slot's CRC and no other, and the reader skips it.

Slots 0 to 3 are written once and never again: the first record, the first crash, the first exit of backboardd or SpringBoard, and System Boot Complete. Slots 4 to 127 are a ring, oldest first. A long boot keeps its early records.

A boot reads both files' first slot, takes the one with the lower boot number, truncates it and numbers the boot one above the other. The two newest boots survive.

## Writing

- The crash and exit hooks set a bit in one atomic word and return. They take no lock and do no I/O.
- The strip's look (every 2 s) copies its pages under a leaf spin lock that nothing nests in, then calls the writer's thread call (`THREAD_QOS_USER_INITIATED`, `THREAD_CALL_OPTIONS_ONCE`; version 1 used `THREAD_CALL_PRIORITY_LOW`, as `SwitchNVRAM` does). The look never waits for it.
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
    tools/package/log_activity.py DECODED_LOG.csv --boot-uuid BOOT_UUID --stop 95.1

It lists each file's records by uptime, names every slot that failed its check, flags more than one boot in a file and missing record numbers, and prints the writer counters. `--body` takes `first`, `first-crash`, `first-exit`, `boot-complete`, a record number or `all`.

`log_activity.py` reads the decoded card log (CSV or JSON lines): records per 10 s, what is left after the last status record, the `SwitchStatusFile:` lines and their gaps. The card's clock is not wall time, so it counts from the first record and anchors on the first `SwitchStall` line. The Boot UUID (printed by `read_status_file.py`) is required: the card keeps older boots' logs, and a log without a record of it is refused.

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

## Run 7 (ran on 2026-12-11)

Run 6 left two questions the file cannot answer: why the writer's request time grew 89, 554, 4189 ms and then no record came (power off about 5 minutes in, not timed), and whether the boot is slow or stuck. The unified log gave nothing for run 6, so every `os_log` line (`SwitchProc`, `SwitchSD`, `SwitchStatusFile`) is out of reach and the record carries what is needed. Debug kernels and the status file only; no UHS, no second core, no Launch Services patch. Version 2 records; the reader still reads run 6's version 1.

| Change | Answers |
| --- | --- |
| Writer at `THREAD_QOS_USER_INITIATED` (`thread_call_allocate_with_qos`, priority 37) instead of `THREAD_CALL_PRIORITY_LOW` (4) | Priority 4 is Clutch's BG bucket and priority 37 its IN bucket; their worst case waits to be picked (`sched_clutch_root_bucket_wcel_us`, both trees) are 250 ms and 37.5 ms. That is a bound on the bucket's turn, not a deadline for a thread, so the effect is read from the wait and run queue columns, not assumed. The writer runs a few ms per 30 s. `THREAD_CALL_PRIORITY_KERNEL` (81) is not used |
| Header, per request (microseconds): wait from the look's ask to the writer's first instruction, open, writes, fsync, close, the thread's CPU time, its time on a run queue (`runnable_timer` minus CPU, read in `save_sched.c`, good to about a quantum) | Wall time divides into waiting to run, running, on a run queue, and the rest. The rest is sleep: on the volume, a lock, or another thread. A long fsync alone is not read as the card |
| `frame_end_why` on the display snapshot, `FEWHY` in the body (bits: 1 vsync armed, 2 flip pending, 4 flip replaced, 8 copy drawing, 16 frame held, 32 kick deferred, 64 present deferred; plain member reads, no call) | With `FE` flat: 0 is an idle compositor, any bit is a frame waiting for an interrupt |
| `LOAD` lines in the body (before `NAMES`): `PROC` rows from `SwitchProc` (CPU of lsd, datamigrator, locationd and the others it follows, and the interval since its last round) and one `SD` line (`switch_sd_status`: requests, MiB, worker busy against wall time, longest request, errors) | Whether lsd is CPU bound (about 30 s of CPU per 30 s) or waiting; whether the card is busy. Two records settle it |

The body is cut at a whole line when it does not fit; a host test fills it with the worst case (16 names, 8 signatures, five 599 byte stall lines, six `PROC` rows of the longest numbers) and checks the cut flag is not set.

How to read run 7 (the build, card and boot steps are run 6's, and each needs its own approval): `read_status_file.py OUT_DIR/Switch` prints a table of the request before each record (wait, open, write, fsync, close, cpu, runq, in ms) and a line of load per record.

| If | Then |
| --- | --- |
| fsync is most of the wall time, runq and cpu are small | the volume (APFS commit, card) is slow; look at `SD busy of wall` |
| runq or wait is most of it | the scheduler: the writer's turn comes late |
| fsync is long, runq small, `SD` busy small | something other than the card: a lock or APFS waiting on another thread |
| lsd `+X in Y ms` is close to Y | lsd is CPU bound; the cost is the CPU, and the time to Boot Complete scales with it |
| lsd `+X` is small and `SD` busy is high | the card is the limit |
| `FE` flat and `FEWHY` 0 | the compositor has nothing to draw; look at what SpringBoard waits for |
| `FE` flat and `FEWHY` not 0 | a frame waits for an interrupt that does not come |

## After run 7

The run 7 records had no `LOAD` lines. `save_io` built the writer's view without the published `machine`, `procs` and `nprocs`; that is fixed, and `xnu_save_run_test` runs the real `save.c` from a look to the bytes in a slot, so a published copy the writer does not name fails a test. Run 8 would carry the lines in every record up to the stop.

The file stopped after the fourth periodic record in runs 6 and 7. Three things can do that, and the log of the boot separates them if logd wrote it (`log_activity.py --boot-uuid`, with the UUID of the boot):

| Lines after 93.6 s | Meaning |
| --- | --- |
| `SwitchStatusFile:` lines every 30 s, `writer in I/O for N ms` with N growing | the look runs and the writer's request does not return: open, write, fsync or close, so the volume or a lock |
| `SwitchStatusFile:` lines every 30 s, `writer idle`, `requests` not rising | the look runs and asks, and the writer's thread call never starts |
| `SwitchStatus:` lines (every 30 s) and no `SwitchStatusFile:` line | not expected: both are written by the same look |
| no line of either kind after 93.6 s | the look stopped, or nothing reached the log: not told apart without more |

An empty log does not mean the kernel stopped. The cards of runs 6 and 7 held no log of their own boots, so this table has no data so far.

## Not established

- Whether a kernel-created file lands on the live Data volume of this boot. `SwitchNVRAM` writes `nvram.bin` the same way. `ls -la OUT_DIR/Switch` on the card copy of an earlier run would show it.
- How much of the last 30 s survives a hand power off depends on APFS committing the fsync.
- Whether the first run shows which processes crash and why. The file only keeps what the exit and crash hooks already see.
