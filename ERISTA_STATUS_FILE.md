# The status file

Design only (2026-12-07 11:13 JST request, owner). Nothing here is built, and no write to a Data volume has been approved. The strip's ledger (`ERISTA_IOS17_DIRECT_BOOT.md`, "Userspace status strip") leaves the screen when direct scan starts, and logd's Persist files stay empty after a hand power off (`ERISTA_DEVICE_RUNS.md`, fifth run). This keeps the same text in a file on the Data volume, where `tools/package/read_run_logs.sh` already collects `Switch/`.

## What it is

A debug kernel (`DEVELOPMENT || DEBUG`, compiled out of release) with the boot-arg `switch-status-file=1`. Without the word it does nothing, and the word is baked only into `//boot:erista_ios17_boot` (the way `no_sd_uhs` is, `boot/defs.bzl`, `tools/package/boot_args.py`), so no other package carries it. It writes `/private/var/Switch/status-0.txt` and `status-1.txt`, a few KiB each, about every 30 s and after the events below. It reads nothing but what the strip already holds.

## Pieces

| New | Where | What |
| --- | --- | --- |
| `save.h` | `kernel/switch/diag` | pure functions the host tests run: the record text, the slot header and CRC, which file a boot takes, the write budget and the failure backoff |
| `save.c` | `kernel/switch/diag`, built into `bsd/kern/kern_exit.c` in `objects.bzl` like `exit.c` | the publish buffer, the writer, `switch_save_data_mounted()` |
| one line | `kern_exec.c` of both XNU trees, after `switch_nvram_data_mounted()` | `switch_save_data_mounted()`, which sets one flag |
| a few lines | `status.c`, `stall.c` | the look publishes its pages; `stall.c` copies the text it already logs |

The display driver, direct scan, EMC, PTSA, the GPU settings, `STATUS_MARKS` and the RTC are not touched.

## Flow

1. The hooks (`switch_status_exit`, `switch_status_crash`) only set a bit in an atomic word: the first crash, an exit of backboardd or SpringBoard. They take no lock and do no I/O. The existing tally lock they already take is unchanged.
2. The look (every 2 s, already a thread call) composes the strip pages as now. When it has finished and holds no other lock, it takes the publish lock, copies the pages, the process lines, the full name list, the fault table and the last stall lines (at most 8 KiB), and drops the lock. Every 15th look, a bit in the atomic word, or the first System Boot Complete asks for a write.
3. A write is asked by `thread_call_enter` of a second thread call, allocated once with `THREAD_CALL_PRIORITY_LOW` (the priority `SwitchNVRAM` uses for its writer) and `THREAD_CALL_OPTIONS_ONCE`, so two writers never overlap. It never runs before `switch_save_data_mounted()`.
4. The writer copies the publish buffer into its own static buffer under the publish lock, drops the lock, then does all file I/O with no lock held: `vnode_open` with `O_NOFOLLOW`, one `vn_rdwr(UIO_WRITE)`, `VNOP_FSYNC(MNT_WAIT)`, `vnode_close`, as `SwitchNVRAM::writeSlot` does.

Lock order: the publish lock is a leaf. It is taken after `tasks_threads_lock`, the status lock and the tally lock have been released, and nothing is acquired under it. No lock is held across I/O. The exit, crash and exception paths and the look never wait for the writer.

## The file

Plain text, two slots of 8 KiB at offsets 0 and 8192 (16 KiB per file, 32 KiB in all), slot `n mod 2` for write `n`, so a torn write leaves the other slot whole. A slot is a header line `SWITCHSTATUS 1 SEQ n LEN l CRC xxxxxxxx` (zlib CRC32 of the body, as `SwitchPanicSave.c`), then:

- `BOOT` uuid (`bootsessionuuid_string`, `NONE` if empty), `KERNEL` uuid (`kernel_uuid_string`, the LC_UUID), `BOOTNO` n, `UP` ms, `BOOTCOMPLETE` ms or 0, `WRITES`, `EVENT WRITES`, `FAILS`, `REASON` (`PERIODIC`, `FIRSTCRASH`, `EXIT`, `BOOTCOMPLETE`, joined)
- pages 1, 2 and 3 as the strip shows them (launchd, backboardd, SpringBoard, datamigrator, migrationpluginwrapper, locationd and lsd with PID, threads, running, blocked and CPU; `CRASH`, `EXIT`, `FIRST`, `TOP`, `LAST` with `PC`, `LR`, `FAR`, `ESR`, `SLIDE`; backboardd's and SpringBoard's last exits)
- every process name with exits, crashes and its last end (the screen keeps three lines of them; the file keeps the 16), and the eight fault signatures with count, number of names and fault
- the last 8 `SwitchStall` lines, as the stall code formats them (the chain of waiting threads, the main thread's `pc` and `lr`, the user frames)

Time is uptime only. The RTC is not read or written.

## Which file a boot takes

At its first write a boot reads the first 256 bytes of both files (a missing file counts as boot 0) and takes the one with the lower `BOOTNO`, opens it with `O_TRUNC`, and uses the other's number plus 1. The two newest boots are on the card, none is mixed with another, and each slot names its boot and kernel.

## Limits and failures

- 1024 periodic and 64 event writes a boot, then no more. Event writes are at least 5 s apart; events inside that window are folded into the next write.
- A failed write leaves its reasons set and tries again no sooner than 10 s later. Five failures in a row turn it off for the boot, with one `SwitchStatusFile:` log line. Nothing panics, nothing waits, and no error reaches a caller.
- Static buffers only (about 18 KiB, debug kernels): no allocation in the I/O path, nothing on the stack.
- The writer can block on a slow card or APFS; only its own thread call blocks. The strip and the stall reports go on.

## Checks

Host: the record text and its bounds, the CRC and the slot choice, the boot choice with missing, torn and equal numbers, the budget and backoff, and source scans (no `vnode_`, `vn_rdwr` or `VNOP_` outside the writer; the hooks and the look hold no I/O; both `kern_exec.c` hooks; `objects.bzl`; the boot-arg word only in the Erista package; no `STATUS_MARKS` or RTC change; release compiles none of it). Mac: the usual `ios17_mac_all.sh` on both kernels.

## Not established, and why it matters

- A kernel-created debug file on the live Data volume of the Erista direct boot has not been written in any recorded run. `SwitchNVRAM` writes `nvram.bin` the same way; whether that driver runs in this boot and the file exists is read from the card's `Switch/` folder.
- How much of the last 30 s survives a hand power off depends on APFS committing the fsync.
- The first write is a device operation and needs its own approval, as does the card update.
