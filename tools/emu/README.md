# tools/emu

An emulated Switch OLED that boots this tree's real boot chain on yellows8's
[tegra_qemu](https://github.com/yellows8/tegra_qemu) (`-machine tegrax1plus`), with the patches in `patches/`. It is
for trying boot, storage and GPU changes before they go to the device, and its results carry less weight than the
device's.

```sh
bazel run //tools/emu:boot -- --kind=ios27                   # build //:boot for iOS 27, boot it for 120 s
bazel run //tools/emu:boot -- --kind=ios17 --sd none --seconds 60 --bootargs -v
bazel run //tools/emu:check -- --kind=ios17 --until launchd  # a gate: 0 milestone, 1 panic, 2 timeout, 3 no kernel log
bazel run //tools/emu:check -- --kind=ios27 --until gpu --sd none  # 4: the GPU kext or its kernel channels failed
bazel run //tools/emu:build                                  # only the emulator: prints its path
bazel test //tools/emu:dc_test                               # the display controller and SMMU under qtest
```

`check` watches the live kernel log and the panic record every 3 s and stops at the first of the milestone (`cores`,
`display`, `gpu`, `sd`, `root`, `launchd`, `early-boot`), a panic or `--timeout`. It prints the panic line or the last
kernel lines, and keeps the run directory. `launchd` is reached at the first kernel line that names a process other than
`init` (pid 1 before its exec) or `kernel_task`, such as launchd's dyld asking for the shared region (`[1(launchd)]`) or
a mount requested by a job launchd spawned. `gpu` is reached when the GPU kext's M3 and M4 have passed and its boot pool
scrub is queued, by which time the self-test's copy-engine fill and fence and the scrubber's pool fills have run on the
model. Some boots never print the scrub's queued line (gpucheck.py says why), so a kernel line 2 s after M3, past the
scrub's own 1 s deadline, also reaches it. Exit 4 means a bring-up FAIL line, a GPU error report from nvkm or the kext,
a fault or stopped channel in `gpu-events.log`, a method its class lacks on GM20B (which the model runs but the GPU
kills the channel for), or a run in which the GPU executed no method or the scrubber no fill. It needs no card
(`--sd none`) and takes about 10 s of wall time. If the kernel runs for 10 polls and no log line comes out, `check`
stops with exit 3 and prints what the reader found: no msgbuf header, or one whose ring is still empty.

### Erista ADT mode

```sh
bazel run //tools/emu:check -- --kind=ios17 --board=erista --until points --sd none \
  --bazel-flag=--//kernel:early_trace=true
bazel run //tools/emu:check -- --kind=ios17 --board=oled --until points --sd none --bazel-flag=--//kernel:early_trace=true
bazel run //tools/emu:check -- --kind=ios17 --board=erista --until points --sd none --compare out/emu/<oled run>/points.json
```

`--board=erista` boots `//boot:erista_package` (the Erista's ADT and DTB, one core) on the same OLED-shaped machine. The
board table is untouched, so the loader and the kernel still see an OLED console: the kernel finds the Erista's
compatible string and the loader's `oled` word disagreeing and, by `SwitchBoardKernel.h`, runs as the unknown board, which
has no features (read from the code, not yet observed). That matches the Erista's feature mask (0) but is not the Erista
row being resolved. The row needs HIDREV major 1 in the model
and `boot` 1, which this mode does not do; the emulator refuses `erista_boot_run`. The default board is `oled`.

`--until points` does not stop at a milestone. It prints twelve separate points (the last two only mean something with an install image) and ends at the root wait panic
(`Failed to mount root device`, expected without a root partition), a found root, another panic or `--timeout`. The
panic comes after 30 s of guest time, which the instruction-counted clock makes slow, so give it a long `--timeout`.

| Point | Evidence |
| --- | --- |
| `adt`, `entry` | the board of the run; the kernel's records or log |
| `stage21` | `switch_early_record[1]` is 21 (a trace kernel with symbols) |
| `vm-return` | `switch_diag_record.ready`, set right after `arm_vm_init` returns |
| `platform`, `startup`, `iokit`, `bsd` | the last `switch_diag_stage` string, ordered by `points.STAGE_ORDER`; a later string implies the earlier points |
| `sd` | a `SwitchSD:` log line |
| `root` | the root wait panic or `BSD root:` |
| `root-found`, `launchd` | with an install image: `BSD root:` and the first process after init |

With an install image (`--sd` or the one in `out/sd`) the exit code is 0 only when the root was found; the root wait
panic then fails the run. With `--sd none` the root wait panic is the expected end and exits 0. A relative `--compare`
path is taken from where `bazel run` was started, then from the workspace root.

### User space (M5)

```sh
bazel run --config=ios17 //tools/emu:check -- --board=oled   --until userspace --sd out/sd/switchroot/ios/IOS17.SII.001 --bazel-flag=--//kernel:early_trace=true
bazel run --config=ios17 //tools/emu:check -- --board=erista --until userspace --sd out/sd/switchroot/ios/IOS17.SII.001 --bazel-flag=--//kernel:early_trace=true --compare out/emu/<oled run>/points.json
```

`--until userspace` runs past `launchd` to `Early boot complete`, then `--hold` more guest seconds (default 30; guest
time from the kernel log stamps, because wall time means nothing with `-icount shift=0`). Extra points: `exec` (the
kernel's `load_init_program` line, which only says the exec was attempted), `launchd` (a process other than init or
kernel_task appears, which is not launchd staying alive), `shared-cache` (launchd's dyld asked for the shared region),
`early-boot` and `stable` (the hold passed with no panic and no `pid 1 exited`). The run ends at once on `pid 1 exited`.
Exit 0 needs `early-boot` and `stable`. It also prints the processes seen, other processes' exits and names that
appear under three or more pids (a restart loop heuristic, not a verdict), and `points.json` keeps them. `--compare`
lists processes only one board started and warns `CONDITIONS DIFFER` when kind, card image, build flags or hold differ.

The card never changes: QEMU opens it with `snapshot=on`, so writes go to a temporary overlay and the `IOS17.SII.*`
files and the cached base stay as they were. `--keep-card` (boot and check) opens it instead on `card-overlay.qcow2` in
the run directory, a qcow2 over the run's `card.vmdk` that outlives QEMU, needs `qemu-img` (`brew install qemu`) and is
never replaced; `--continue-card out/emu/<run>` boots again on that run's card with a new overlay over its overlay
(which is not written); `bazel run //tools/emu:prefetch_extract -- out/emu/<run>` copies `.boot-prefetch` out of its
Preboot volume read only (`ERISTA_BOOT_PREFETCH.md`). Each run has its own directory (`out/emu/<kind>-<board>-<time>`)
and its own FAT clone and overlay, so the OLED and Erista runs share only read-only inputs: the image, the cached base,
and the kernel when the flags match.

Each point is `direct`, `implied`, `unobservable` (the record could not be read) or `missing`. `--compare` takes the
`points.json` of an `--board=oled` run with the same kind, card and flags and names each miss as the ADT's (the OLED run
reaches it) or common (neither does: the emulator or the kernel). A run proves what the kernel does with the Erista's
ADT. It does not show how a Cortex-A57 or the Erista's SoC behave.

`--kind` builds `//:boot` with `--//ipsw:kind` in the output base `bazel run` itself uses. `--bazel-flag` passes flags
to that build (for example `--bazel-flag=--config=agent`). `--package DIR` boots an existing `//:boot` output instead,
and `--kernel` names its prelinked kernel, whose `_msgbufp` locates the live log. A release kernel has no `_msgbufp`, so
without one check finds the msgbuf header by scanning the kernel's memory. Guest time follows executed instructions, one
nanosecond each (`-icount shift=0`, one host thread for all four cores), so neither a busy Mac nor TCG's own speed can
expire a driver's timeout before the work it waits for has run. Kernel log times are then instruction-scaled seconds,
close to the A57's CPU time, not wall time. With one thread per core (`--mttcg`) at load 50, or with guest time kept to
the wall clock (`shift=auto`), drivers panicked on interrupts that had not been lost. `--mttcg` is faster on an idle
Mac. The run directory is `out/emu/<kind>-<time>` unless `--out` names one:

| File | What |
|---|---|
| `summary.txt` | How far it got: firmware, secondary cores, core PCs, the panic, the last kernel lines |
| `uart-a.log` | bl31, U-Boot, the boot script, the exporter and the loader, on UART-A |
| `kernel.log`, `panic.txt` | The kernel's log (XNU's msgbuf, read live through a core's MMU) and its panic record |
| `screen.png`, `framebuffer.png` | What display controller A sends the panel (its windows blended), and hekate's framebuffer |
| `registers.txt` | Every core's registers when the run stopped |
| `gpu-methods.log` | Every class method a GPU channel ran, named from Mesa's class headers, invalid ones flagged |
| `gpu-events.log` | The GPU's bring-up (falcons, PMU and FECS commands, runlists), MMU faults, stopped channels |

## What runs

Core 0 starts in `firmware/regwrite.S`, which replays the register writes in `hekate.py`: hekate's display bring-up,
the memory controller's carveouts, the microsecond timer and the BL31 parameters in PMC scratch. It then enters
switchroot's `bl31.bin` the way hekate's l4t launcher does. From there on everything is the real thing: bl31,
switchroot's U-Boot (its console on UART-A, as hekate's `uart_port=1` sets it), the boot script, the SD exporter, the
loader and XNU. Secondary cores start through bl31's PSCI and the flow controller, on Tegra's own GIC. Idle cores
power down in C7 through bl31's CPU_SUSPEND, and the flow controller brings them back through their reset vector
when the GIC (an SGI or SPI) or the legacy interrupt controller (TMR10-13) has something pending for them.

The SD card is a 2 TiB VMDK of flat extents. It holds hekate's hybrid MBR and GPT, a FAT with the run's boot files
and `bootargs.txt`, and the iOS partition, which maps straight onto the install image from `bazel run //:image`
(`out/sd/switchroot/ios/IOS<NN>.SII.*` in this checkout or the main one, else
`~/Library/Caches/switch-ios/sd-<build>/switchroot/ios/`). QEMU writes to a snapshot overlay (or a kept qcow2 over it), so a run
never changes the image. The card is 2 TiB rather than the real 1 TB because QEMU only takes power-of-two cards.

The GPU (patch 0030) answers our TegraGM20B kext's bring-up with synthesized firmware: the PMU's ACR load and
RTOS messages, FECS's method interface. It runs channels: runlists, GPFIFO and pushbuffer parsing, host semaphores,
syncpoint increments, and the copy engine's copies and fills. Every access goes through a real GMMU walk from the
channel's instance block. A bad or unmapped VA, or a write to a read-only page, raises the fault GM20B reports (the
fault record at 0x2800 + unit, PFIFO's MMU_FAULT interrupt) and stops the channel. 3D, compute and 2D methods are
logged, never drawn, apart from their report semaphores.

## Caches

Every worktree and output base on the Mac shares these, under `~/Library/Caches/switch-ios`:

- `tegra-qemu/entries/<key>` is the emulator. Its key covers the pinned commit, every patch byte and the configure
  flags. A changed patch costs one rebuild on a shared ninja tree, which recompiles only the files the patch touches.
- `sd-base/entries/<key>` is a card base per install image (APFS clones of its parts, the tables, an empty FAT),
  keyed by the image's manifest. The clones keep an old image's blocks on disk after `//:image` replaces it; delete
  old entries to get the space back.

Each entry is built under a lock and renamed into place, so a second builder waits and then reuses it. Building the
emulator needs Homebrew's glib, pixman, libgcrypt, dtc, pkgconf, ninja and mtools, and `uv`.

## How far to trust it

Modelled: the Cortex-A57 cores (CPUECTLR included), GICv2 behind the legacy interrupt controller, the flow
controller, PMC, CAR, MC, fuses, I2C with the PMIC and its RTC, display controller A, the SMMU for the display's reads,
and SDMMC1 as an SD Host Controller 3.00 in Tegra's v4 mode.

Display controller A keeps three copies of each window register. `*_UPDATE` copies the assembly copy to the armed
one, and `*_ACT_REQ` reads 1 until the next frame end makes the armed copy active. Windows A to D scan pitch or
block-linear surfaces in B8G8R8A8, R8G8B8A8, B5G6R5 or 4:2:0 (through the window's CSC), scale by their DDA increments,
turn with `SCAN_COLUMN` and blend by depth. The CRC unit reads 0 at the first frame end after it is turned on and the
first frame's CRC at the second, as the Switch's does.

Different from the hardware:

- Timing. CPU speed, DRAM and every device latency are QEMU's, not the Switch's.
- V_BLANK, FRAME_END, every latch and the CRC happen at one instant per frame, and line-counter latching
  (`HCNTR_SEL`) takes effect on the write. V_PULSE2, underflows, the cursor, colour keys and the filters are
  missing; scaling takes the nearest pixel.
- The CRC is CRC-32C over the active pixels' 24-bit RGB, so its values differ from the device's: no public source
  gives the hardware's algorithm. Our driver only compares CRCs with each other.
- The SMMU has no TLB, so stale-translation bugs don't show. A fault, or a read outside DRAM, reads zeros and logs one
  line per page in `qemu-guest.log`.
- The SD card stays in U-Boot's 48 MHz mode. The controller reports no SDR104, so SwitchSD's SDR104 bring-up does not
  run.
- No BPMP firmware runs, so the EMC keeps its rate.
- No GPU falcon code runs and nothing is drawn. The GMMU has no TLB, so stale-translation bugs don't show. A channel's
  work runs to completion when its GP_PUT is written or the host's 200 us poll comes, in runlist order on one PBDMA,
  without timeslicing or preemption, so PBDMA and engine status always read idle and a channel waiting on a semaphore
  acquire looks idle to the kext's hang checks. There is no L2: every GPU access goes to DRAM, so a missing L2 flush or
  invalidate goes unnoticed (M3's L2-cached target included). An invalid pushbuffer header stops its channel without the
  PBDMA interrupt the hardware raises.
- Missing: security engine keys, TSEC, audio, USB, and the Wi-Fi and Bluetooth radios behind their buses.

A boot that gets further here is a hint. A panic here is a lead to check on the device.

### GUI points (M6)

```sh
bazel run //tools/emu:check -- --kind=ios17 --board=erista --until gui --hold 60
```

Runs on past Early boot complete for `--hold` guest seconds, or until System Boot Complete is 5 s old, and saves
`shot-display-active`, `shot-springboard` and `shot-boot-complete` when each point first appears (`screen` is the last
frame). A frame is a PNG, or a PPM when QEMU has no libpng; the build asks for libpng, so a PPM means an old binary. A
frame that could not be saved is listed as not saved, with QEMU's reason in `screen.txt` or `shot-<point>.txt`, and the
exit code is 5, not the 2 of a blank frame. `bazel run //tools/emu:gui -- out/emu/<run>...` prints the points of saved
runs; each line says when the point was first seen, which tells a run that waited 30 s for an accelerator from one that
did not. `gui.py` judges twelve points from the kernel's SwitchSched, SwitchDisplay, SwitchStall and SwitchAccelStub
lines and from the frames: backboardd and its render server, display swaps, SpringBoard seen and its main thread run,
System Boot Complete, pixels, `accel-registered`, `accel-matched`, `cpu-render`, `springboard-wait` and no name under three pids. System Boot
Complete and pixels are separate: Boot Complete comes about 3 s after SpringBoard dismissed the boot logo.

The kernel draws the Apple logo, its progress bar and the XNU diagnostic text, so a frame with colours in it is not yet
a user-space frame. `screen.py` sorts every saved frame into `blank`, `kernel-diagnostics` (every colour is one that
`diagnostics/switch` draws with, or black, in either channel order: the "XNU VM INITIALIZED" band, the HUD, the panic
page), `boot-logo` (small, grey, central), `console-text` (a few flat colours in sparse strokes, any other tint) or
`gui-candidate`. A frame that borrows those colours but adds one more is a candidate. `pixels` is `direct` only when one
frame is a candidate, and exit 0 means that. The thresholds are not measured on a home screen: each line prints the
measures, retune them against the first real one. The stub being in the registry, the stub being matched (what `IOServiceGetMatchingServices` lists) and the CPU renderer drawing
(`cpu-render`, at most `implied`: the stub, a candidate frame and no render GPU thread) are separate points.
Statistics lines exist in DEVELOPMENT kernels only; without them the points read `unobservable`. `switch-no-gpu` goes in
with `--bootargs`.

## Patches

`patches/*.patch` change GPL-2.0-or-later QEMU files and are under that licence. The build copies QEMU's COPYING
files next to the binary.

`0033` makes a WDT expiry PERIOD periods of its source timer, counted from START, as the kernel's heartbeat and Linux's
`tegra_wdt.c` program it. Before it every timer period was an expiry and START did not stop the next one, so a WDT
reset came about 0.25 s after START whatever the beats. `wdtmodel/wdtmodel_test.py` compiles the model from the build's
source tree against stubs and checks the expiry times (`TEGRA_QEMU_SRC` names another tree). A kernel panic now resets
through WDT0 after its `seconds`, not 0.25 s later.
