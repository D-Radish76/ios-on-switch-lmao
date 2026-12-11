# Erista: roadmap to the iPadOS 17 home screen

**Scope (owner, 2026-12-04 11:00 JST).** This project is the Erista only. The OLED belongs to another developer: no OLED regression runs, no OLED touch or QMP work, and OLED behaviour is not a condition of the Erista work. Existing OLED code is not changed on purpose. Priorities: a safe recovery path on the device, reuse of the T1 to T4 results, the WDT and timer-reset questions, Erista fan, temperature and overheat design, the differences between the console and the emulator, the device package, VM done with a clean return to hekate, and finally the lock screen on the device. Steps that need the console wait for a written owner approval; `ERISTA_DEVICE_INTRO.md` section 9 lists them. First in line is T4-A1, prepared in `ERISTA_T4A1_PREP.md` and awaiting the owner's final written approval. The Mac verified `97931839f` (Bazel 5 of 5, mutation test pass, `diag_images` 14 of 14 with Homebrew clang 23.1.7); the four final checks and the card steps with the real package path are in that file. The final checks at `f85e53302` passed on the Mac (13 images SAME, audit passed, package IDENTICAL); the `loader.dis` cmp difference, the open safety items and the read only card pre-check are in the same file. The verified package is kept, not rebuilt (`~/t4a1-verified-97931839f`, read only); the `cmp` and tool questions are closed; the card pre-check is `READY FOR THE OWNER`. The prep file now holds the RCM and hekate rehearsal still to be done and the step list for the run day. The owner rehearsed the way back on 2026-12-04 11:47 JST (hekate in 5 s, 7 diagnostic entries listed, POWER hold to RCM and a second hekate start worked; second start time and temperature after not measured; way back with an armed timer still unknown). `ERISTA_T4A1_APPROVAL.md` is the final approval sheet with the commands. The run and the card write are not approved.


Written 2026-11-30. Goal: SpringBoard and the home screen on an original Switch (HAC-001, Erista T210) with iPadOS 17 (xnu-10063.141.1, `--config=ios17`). iOS 27 is out of scope. This file replaces `ERISTA_PORT_ROADMAP.md` as the plan; it approves nothing. Every console run still needs the owner's written approval, `boot` stays 0, the feature mask stays 0, T3 and T4 are not waived, and the first XNU run is on HOLD.

Source reading only. Nothing was built or run for this file. Bazel is not installed in the session that wrote it.

## Evidence levels

| Level | Meaning |
| --- | --- |
| Implemented | The code exists in the tree |
| Built | Bazel built it on the owner's Mac |
| Host verified | A host test, static audit or emulator run passed |
| Device verified | Observed on an Erista |

Each level includes nothing of the next. The emulator (`tools/emu`) is host verification: it models an OLED-shaped SoC, not the Erista, and its results carry less weight than the device's.

What is device verified on the Erista is all at loader level (EL1 state, DRAM banks, MC words, GIC reads, timer frequency, `PSCI SYSTEM_RESET` back to hekate, TMP451, SDMMC1 clock and reset, sector 0 read). No XNU instruction has run on an Erista.

## Milestones

The three early milestones are separate. Each can fail alone, and passing one says nothing about the next.

| Milestone | Passes when | Device state |
| --- | --- | --- |
| M1: stage 21 | The trace kernel records stage 21 (`switch_early_record[1]`, marks 1 to 21 drawn). `arm_vm_init` may not have returned yet | never run |
| M2: return from `arm_vm_init` | `arm_vm_init` returned (`switch_diag_record.ready`, text `XNU VM INITIALIZED`), then `PE_init_platform(TRUE)` and `machine_startup` ran with no planned stop | never run |
| M3: IOKit init onward | `PE_init_iokit`, `bsd_init` and IOKit matching run; with no root partition the expected end is the 30 s root wait and a `Failed to mount root device` panic | never run |
| M4: root mounted | `vfs_mountroot` succeeds on the SD card | never run |
| M5: launchd alive | First user process stays up | never run |
| M6: pixels | Anything beyond the text console is drawn by iPadOS | never run |
| M7: SpringBoard | Home screen visible | never run |

Stage 21 is set before `arm_vm_init` returns (`switch_diag_vm_stage21`), so M1 says nothing about M2. With `switch_stop_after_vm` the first run ends by firmware call (`PSCI SYSTEM_RESET`, built and host checked only) right after M2's first half; the run with no planned stop is the rest of M2. The interrupt controller is absent from the Erista ADT, so `pe_arm_map_interrupt_controller` finds nothing and `pe_arm_init_timer` is skipped (inferred harmless, `ERISTA_XNU_EARLY_INIT.md`). M3 is the first code that depends on interrupts.

## Emulator check of M1 to M3 (host verified only)

`tools/emu` can boot the Erista package (`--board=erista`, `//boot:erista_package`: Erista ADT, one core, real board table) on its OLED-shaped machine and report ten separate points with `--until points`: ADT given, kernel entry, stage 21, return from `arm_vm_init`, `PE_init_platform(TRUE)`, `machine_startup`, IOKit initialisation, `bsd_init`, SD driver started, root wait panic. See `tools/emu/README.md`. Status at this commit: implemented and unit tested (`points_test`, `boot_test`, `check_test`, `emu_isolation_test`, run on the session's Python); not built and not run under Bazel or the emulator.

What a pass would show: the kernel's behaviour with the Erista ADT and no feature bits. What it would not show: anything about a Cortex-A57, the Erista's SoC, HIDREV major 1, MAX77621 or the panel. Because the machine reports an OLED, the kernel sees the loader's `oled` word and the ADT's Erista compatible string disagree and, by `SwitchBoardKernel.h`, runs as the unknown board (features 0). That is read from the code, not observed. Resolving the real Erista row in the emulator needs HIDREV major 1 in the model and the first-XNU board table (`erista_boot_run`), which the emulator refuses; that stays a separate, unapproved step.

Feature gate to the SD driver (read from `SwitchRootBoot.c`): with feature mask 0 the board thread starts only the watchdog. The SD block driver is not in that table and publishes from `switch_root_boot_prepare` after IOBSD, so it is not blocked by the mask. It writes MAX77620 LDO2 over I2C5 itself, so it does not need `SWITCH_FEATURE_PMIC` either. Whether the card initialises on the Erista's SDMMC1 under XNU is unknown. The emulator run only shows the driver starting against the emulated controller.

## Emulator results for M1 to M3 (host verified, Mac, 2026-11-30)

Run on the owner's Mac against commit `5a3454746`: iOS 17, `early_trace=true`, `--sd none`, tegra_qemu `dce9c1a8`, OLED package and Erista package. The emulator tests (5 of 5) and the board and package tests (4 of 4) passed, the 14 diagnostic hashes matched, and both packages built.

| Point | OLED | Erista ADT | Milestone |
| --- | --- | --- | --- |
| ADT given | missing | direct | |
| kernel entry | direct | direct | |
| stage 21 | direct | direct | M1 (direct) |
| return from `arm_vm_init` | implied | implied | M2 (indirect) |
| `PE_init_platform`, `machine_startup` | implied | implied | M2 (indirect) |
| IOKit init, `bsd_init` | implied | implied | M3 (indirect) |
| SD driver | direct | direct | |
| root | direct | direct | |

Both boards ended on the same panic, `Failed to mount root device @IOKitBSDInit.cpp:1021`, the expected root wait. "Implied" means a later point proves it; the kernel's own record for those points was not read. Why is not known yet (the symbol may not be exported, or the sample missed it). This shows what the kernel does with the Erista ADT on an OLED-shaped model. It is not evidence about the Erista or a Cortex-A57, and it is not the Erista board row (the kernel ran as the unknown board).

## M4 preparation: APFS root mount (offline)

What exists, all shared by both boards:

- The image: `bazel run --config=ios17 //:image` writes `out/sd/switchroot/ios/IOS17.SII.001` (macOS only: IPSW download, `hdiutil`, `fsck_apfs`; `//:image_dry_run` prints the plan). The emulator maps that file onto the card's APFS partition without copying (`tools/emu/sdcard.py`), so the Erista run needs no second image.
- Root selection: the ADT's `/chosen/root-matching` names the System volume UUID. `adt_edit.with_root_volume` writes it from the kind's pins in the same package step for the OLED and the Erista package. The driver's `kRootUUID` is `SWITCH_OS_VOLUME_UUID` from the same pins. Both Erista and OLED ADT profiles are `storage_probe, root_boot, full_ram`.
- Order in the kernel: `switch_boot_autoconf_done`, then `switch_root_boot_prepare` publishes `NativeSwitchBlock` after IOBSD (publishing earlier deadlocks with APFS). `switch_boot_load_apfs` loads `com.apple.filesystems.apfs`. `IOFindBSDRoot` matches the volume, `vfs_mountroot` mounts it read only, and `switch_boot_root_authorized` accepts the missing Apple personalization only for that device.
- Features: the SD driver, APFS load and root authorisation are not in the feature table, so mask 0 does not block the mount. The board thread starts only the watchdog. This is read from the code; nothing has mounted a root with the Erista ADT yet.

Differences for the Erista that remain open on a real console: HIDREV major 1 skips the UHS path, the CMD49 pair is written regardless, DMA through `TegraSMMU` on a T210 is unmeasured, and the card layout must satisfy the loader's SD reference (rows 16 and 18 of `ERISTA_NATIVE_PORT_PLAN.md`). None of these can be shown by the emulator.

Mac commands (nothing here touches a device or a physical card):

```sh
bazel run --config=ios17 //:image_dry_run
bazel run --config=ios17 //:image
bazel run --config=ios17 //tools/emu:check -- --board=oled --until points \
  --sd out/sd/switchroot/ios/IOS17.SII.001 --bazel-flag=--//kernel:early_trace=true
bazel run --config=ios17 //tools/emu:check -- --board=erista --until points \
  --sd out/sd/switchroot/ios/IOS17.SII.001 --bazel-flag=--//kernel:early_trace=true \
  --compare out/emu/<oled run>/points.json
```

With an image the run passes only when `BSD root:` appears (`root-found`); the next point, `launchd`, is the first process after init. A run that still ends at `Failed to mount root device` with the image means the card, the root match or the block driver differs, and `--compare` says whether the OLED run has the same problem.

## M4 result (host verified, Mac, 2026-11-30, commit `b7920ada6`)

Image: iPadOS 17.7.11 (21H461). `//:image_dry_run` passed; `//:image` built System, Data and Preboot, the overlay (79 files), passed `fsck_apfs`, packed 9915990016 bytes in three files (`IOS17.SII.001` to `.003`), minimum partition 17589 MiB.

Both boards ran on that one image with `early_trace=true`. The OLED run reached 11 of 11 points and the Erista ADT run 12 of 12 (the `adt` point exists only for it). All 11 shared points were reached by both runs, including `sd`, `root`, `root-found` and `launchd`. `--compare` with an absolute path ended normally. M4 is recorded as passed on the OLED-shaped model with the Erista ADT.

Limits: `launchd` means a process other than init appeared after the root mounted. It is evidence that user space started, not that launchd keeps running. Nothing here concerns the Erista's SDMMC1, DMA, a Cortex-A57 or the Erista board row (the kernel ran as the unknown board).

## M5 preparation: user space and launchd (offline)

Already in `tools/emu` and reused: `--until launchd` (first process other than init or kernel_task in the log), `--until early-boot` (launchd's `Early boot complete` System Event, after it mapped the shared cache and ran its boot tasks), the msgbuf reader, the panic record and the points table. Added: `--until userspace` (see `tools/emu/README.md`): the points `exec`, `shared-cache`, `early-boot`, `stable`; pid 1 exit as an immediate failure; the processes seen, other exits and a restart heuristic; a `--hold` in guest seconds; comparison conditions in `points.json`.

What the checks cannot see: whether launchd's jobs keep running past the hold, which services are expected (no list is invented here: the OLED run's process list is the baseline, and `--compare` shows what the Erista ADT run lacks), and anything in the Apple userland that logs nothing to the kernel buffer.

Effect of features 0 and the unknown board on user space, read from the code:

- `AKSDeviceKey` derives the AppleKeyStore device key from the fuse chip ID and panics if it is implausible. It needs no SE2; the SE2 probe is a development build read only check. Both boards take the same path.
- The watchdog skips the sensor wait when SENSORS is off, so thermal monitoring is off at once. `SwitchPMIC` skips thermal, wireless and the RTC mark with their bits off.
- Features off means those drivers are absent. Daemons that wait for them (Wi-Fi, Bluetooth, sensors, buttons, GPU) may wait or fail, and the process list difference shows it. Nothing in the early boot path is known to depend on a feature.
- The kernel resolves `nintendo,icosa` to the Erista row by compatible string, so `cpu.c`'s cache idle check sees an Erista row with no features, even though the loader word and registers say OLED.

Independence of the two runs (QEMU `snapshot=on` plus per-run directories, now named `<kind>-<board>-<time>`): the image is not written, and the runs share only read-only inputs. Check it on the Mac by hashing the three `IOS17.SII.*` files before and after (`shasum -a 256 out/sd/switchroot/ios/IOS17.SII.00*`). Runs are comparable only with the same kind, image, build flags and hold; `--compare` warns when they are not.

Mac commands:

```sh
shasum -a 256 out/sd/switchroot/ios/IOS17.SII.00* > /tmp/sii-before.txt
bazel run --config=ios17 //tools/emu:check -- --board=oled --until userspace \
  --sd out/sd/switchroot/ios/IOS17.SII.001 --bazel-flag=--//kernel:early_trace=true --timeout 1800
bazel run --config=ios17 //tools/emu:check -- --board=erista --until userspace \
  --sd out/sd/switchroot/ios/IOS17.SII.001 --bazel-flag=--//kernel:early_trace=true --timeout 1800 \
  --compare out/emu/<oled run>/points.json
shasum -a 256 out/sd/switchroot/ios/IOS17.SII.00* | diff - /tmp/sii-before.txt && echo image unchanged
```

## M5 result (host verified, Mac, 2026-11-30, commit `0050d3a58`)

Same image, flags and hold for both boards; the three `IOS17.SII.*` hashes were identical before and after. OLED: 15 of 15 points, `--until userspace` exit 0, processes seen: `launchd`. Erista ADT: `exec`, `shared-cache` and `early-boot` direct, `stable` missing (15 of 16), exit 1, processes seen: `launchd`. M5 is recorded as passed for the OLED run and as failed at `stable` for the Erista ADT run: it reached `Early boot complete`, then panicked.

The panic, `SwitchSD: SDMMC1 interrupt lost: STATUS 0x3 awaited 0x3ff0002` (`NativeSwitchBlock.cpp:1187`), was taken on CPU 0 with INTID 46: fired 0, registered 1, soft-off 0, GIC enabled, pending 1 then 0, active 0, dispatch 0 to 0, filter 0 to 0, priority `0xa0`, target `0x1`, LIC IER 1, CPU0 RPR `0xa0`, HPPIR `0x2e` then `0x3ff`, APR 0, PMR `0xfe`, MC all 0.

## SDMMC1 interrupt held off (analysis, not yet a cause)

The cause is not found. What the dump and the code establish:

- The line is not lost. STATUS has the awaited bit, the controller raised it, and the distributor had INTID 46 pending, enabled, targeted at CPU 0 and first in HPPIR (`0x2e`). The GIC did not signal it to CPU 0: the CPU interface was running at `0xa0`, the same priority as every SPI (`kSpiPriority`), and GICv2 signals only a strictly higher priority than the running priority. "Pending 1 then 0" is most likely the driver masking the line after the wait ended (`SIGNAL_ENABLE` 0), since `dispatch` and `filter` stayed 0; not checked.
- Something on CPU 0 has been acknowledged at priority `0xa0` and not ended, or the model reports a running priority nobody holds. `ArmCpu`'s acknowledge loop ends every acknowledge once with its own value (host test `EveryAcknowledgeIsEndedOnceWithItsOwnValue`), so a leak would have to come from outside that loop, or the cause is in the model.
- `fired 0` is not "the first SD command of the run". The saved log shows the kernel initialising twice (about 0.3 s and about 21.2 s), the first boot read the SD card and recognised APFS, and the panic belongs to the second boot. `fired 0` counts that boot only. The earlier reading is withdrawn. See the 2026-12-01 result below.
- APR 0 with RPR `0xa0` is not a contradiction by itself: the driver reads GICC_APR (0xd0) only. In a GIC with security extensions a non-secure interrupt may be recorded in GICC_NSAPR (0xe0) instead (from memory of QEMU's `arm_gic.c`, to check in its source on the Mac), which no dump read until now.
- The OLED run takes the same SD path on CPU 0 at the same priority and passes, so the code path works there. Differences to separate: one core in the ADT against four; the unknown board with feature mask 0 against the OLED row with its drivers (the OLED boot takes other SPIs first); the Erista ADT's interrupt nodes.
- Board reports: the kernel has two readers. `switch_board_current` (feature gating) needs the loader word, the registers and the compatible string to agree, and on the OLED-shaped model with the Erista ADT they do not, so it is the unknown board with no features. `switch_board_by_compatible` (`cpu.c` cache idle) reads only the compatible string and gives the Erista row. Earlier reports used "unknown board" for the first and "Erista row" for the second; both hold, for different readers. Neither is a Cortex-A57 result.

### Two initialisations in the saved Erista log (17:23 JST)

Read from source, not yet from the run directory:

- A second start is a restart, not a resume. "SwitchSD: host version", "card identification skipped" and "SwitchDisplay: vsync from the DC A vblank interrupt" are printed once from the drivers' start paths (`NativeSwitchBlock.cpp`, `NativeLegacyDisplay.cpp`), and `pe_arm_map_interrupt_controller` runs at platform init. A core waking from C7 does not run them.
- The kernel stamps keep counting (21.2 s). Whether a QEMU system reset re-bases them is not known, so the stamps alone do not separate a reset from a kernel re-entry.
- `kernel.log` is the union of the live message buffer and the lines polled during the run, sorted by stamp and deduplicated on stamp plus text (`report.summarize`, `report.kernel_log`). Lines of the first boot survive only because they were polled. A log artifact is possible for a missing line, not for a second `host version` line at a different stamp.
- The heartbeat arms from `NativeSwitchWatchdog::connectedGated` when watchdogd connects, in `DEVELOPMENT || DEBUG` kernels only, and not behind a feature bit, so features 0 does not stop it. A release kernel never arms it. The arming line sits in the `off_` branch, which is what a boot without monitoring prints.
- 9.17 s plus the first WDT4 expiry (11.75 to 12 s) is 21.17 to 21.2 s, the stamp of the second `pe_arm_init_interrupts`. This agrees with the heartbeat's own contract (interrupt at the first expiry, warm reset at the fourth) only if the model resets at the first expiry or the beat thread stopped beating. Neither is shown.
- The panic poll (`Watch`) stops the run at the first panic text it sees. A heartbeat panic in the first boot would have ended the run there, so the first boot most likely ended without a panic record.
- WDT4 interrupt handling: `switch_heartbeat_interrupt` returns if the status has no interrupt bit, clears it with START when the core state is healthy, and panics otherwise. The filter returns false, so the action is never queued. ACK and EOI are `ArmCpu`'s, the same loop every interrupt takes.

What this changes: the question is no longer why the first SD command hangs. It is why the first boot ends at about 21 s, and what state the second boot inherits. The SD controller and GIC models are reset by a QEMU system reset, so a stuck RPR in the second boot would need state that survives it (guest RAM, PMC scratch, the model's reset handler), or the second start is a re-entry without a reset. WDT is a lead, not a cause.

Mac commands to settle it (read only, saved run):

```sh
R=$(ls -dt out/emu/ios17-erista-* | head -1)
grep -n "pe_arm_init_interrupts\|Darwin Kernel\|SwitchWatchdog\|SwitchHeartbeat\|SwitchSD: host\|panic" $R/kernel.log
grep -c "Darwin Kernel Version" $R/kernel.log
grep -n -i "reset\|watchdog\|wdt\|guest error\|unimplemented" $R/qemu-guest.log | head -40
O=$(ls -dt out/emu/ios17-oled-* | head -1)
grep -n "SwitchWatchdog\|SwitchHeartbeat" $O/kernel.log
grep -n -i "wdt\|reset" ~/Library/Caches/switch-ios/tegra-qemu/src/hw/timer/tegra*.c | head -40
```

If the Erista log has the heartbeat line and the OLED log has none, the heartbeat explains the difference between the boards. If both have it, the beat thread or the WDT4 model differs on one core. Either answer is about the emulator run first; a real Erista with a debug kernel and no heartbeat hold would hit the same arm path.

Open candidates, none yet shown: (1) an interrupt on CPU 0 acknowledged and not ended before SD starts (kernel); (2) the model's running priority or the NS and secure APR bookkeeping after an EOI (emulator); (3) a state of the 1-core boot such as the self-IPI each `ArmCpu` sends at start (`signalCPU(this)`). No fix, timeout change or polling switch was made.

Diagnostics added (development builds only, nothing in release): the CPU line of the lost-interrupt panic now also prints GICC_NSAPR, GICC_CTLR, GICC_BPR and the last IAR and EOIR value written by each core. An IAR that differs from the EOIR names the interrupt that was never ended. The SD driver's buffers grew to hold it. These are built and run only on the Mac.

Logs to pull from the saved Erista run (read only):

```sh
R=$(ls -dt out/emu/ios17-erista-* | head -1)
cat $R/panic.txt
grep -n "SwitchSD\|ArmGIC\|ArmCpu\|interrupt" $R/kernel.log | head -80
grep -n "PSTATE\|CPU#" $R/registers.txt | head -20
O=$(ls -dt out/emu/ios17-oled-* | head -1)
grep -n "SwitchSD\|ArmGIC\|ArmCpu" $O/kernel.log | head -80
grep -n "running_priority\|gic_drop_prio\|nsapr\|gic_activate_irq" ~/Library/Caches/switch-ios/tegra-qemu/src/hw/intc/arm_gic.c | head -40
```

Then rebuild and rerun the Erista check (`--until userspace`); the panic line now carries the added fields.

### Mac result: the second start is a WDT4 system reset (2026-12-01)

Measured on the Mac, Erista ADT run, OLED-shaped model:

| Time (guest s) | Event |
| --- | --- |
| 0.292912 | first `Darwin Kernel Version` |
| 0.848961 | APFS boot device recognised |
| 9.102436 | userspace watchdog off (sensors absent) |
| 9.170037 | WDT4 heartbeat armed |
| 21.209350 | second `Darwin Kernel Version` (two in the log) |
| after it | `SDMMC1 interrupt lost` panic |

`qemu-guest.log` line 60: `tegra.wdt: Requesting a system reset.` The OLED log has no `SwitchWatchdog` or `SwitchHeartbeat` line. So the "second initialisation" is a QEMU system reset requested by the WDT model, and `fired 0` is the second boot's count. The first boot was healthy through APFS recognition.

Analysis from the repository (the QEMU model source could not be fetched here, see the commands below):

1. When the model requests a reset is not known yet. The delay from arm to reset is 12.04 s, the length of WDT4's first expiry (48 ticks of 250 ms). The driver's contract is an interrupt at the first expiry and a reset at the fourth (48 s), from Linux `tegra_wdt.c`. A model that resets at the first expiry, or that has no expiry counter, disagrees with that contract. Not shown until the model is read.
2. Why the beats did not prevent it is open. The beat thread restarts WDT4 every 4 to 6 s (4 s plus 2 s leeway). Three candidates: the thread never ran (the only core was powered down in C7 and its TMR10 wake did not arrive, a freeze that the heartbeat is meant to catch); the model ignores the START command as a restart; a beat ran and found WDT4 not programmed (that logs `SwitchHeartbeat: a beat found WDT4 not running`).
3. Why only the Erista run shows it is the order of events, not the board. `NativeSwitchWatchdog::connectedGated` arms the heartbeat in debug kernels on watchdogd's first connect. With the SENSORS feature absent (features 0) the first open turns monitoring off at once, which is the 9.10 s line, and arms the heartbeat 0.07 s later. With SENSORS present (OLED) the first open waits up to 180 s for thermalmonitord to read every sensor, so the OLED run (about 30 s of hold) most likely never reached the arm. Prediction to test: an OLED run held long enough to pass the sensor wait arms the heartbeat too and meets the same model.
4. Dependencies: heartbeat arm needs `DEVELOPMENT || DEBUG` and watchdogd's connect (not a feature bit, not the board). The beat needs a runnable kernel thread, hence a core that wakes from C7 (ArmCpuIdle, per-core TMR10 to 13, `wake` through the flow controller, one core in the ADT). The unknown-board and features 0 state only decides how early the arm happens. Release builds carry none of it.

What this does and does not explain: it explains the restart. The SDMMC1 panic on the second boot is still unexplained. Candidates: model state that a system reset does not clear (guest RAM stays; the SD, GIC or LIC models may keep state; PMC scratch), or the second boot meeting the heartbeat's own WDT4 state. Discriminator without a kernel change: reset the OLED run once with the monitor (`system_reset`) after early boot and see whether its second boot panics on SDMMC1. If it does, the reset path is the cause and the Erista ADT is innocent.

Fix design (not implemented, waiting for approval). All options stay out of kernel and driver code:

- A. Patch the QEMU WDT model (`tools/emu/patches/0033-tegra-wdt-expiry-count.patch`) so that expiry 1 raises the interrupt, expiry 4 requests the reset and START clears the count. This matches the TRM contract the driver was written to. Chosen only if the model source shows it deviates.
- B. If the model already follows the contract, the cause is the missing beats: then the fix is in the emulator's C7 wake for one core (a patch beside 0004), after the logs below name the lost wake.
- C. Add `--reset-at SECONDS` to `tools/emu/check.py`, which sends `system_reset` to the monitor. Tooling only, used for the discriminator above.
- Not proposed: disabling the heartbeat for the emulator run in kernel code, a longer WDT period in real code, or panic handling changes.

Read the model and the saved run on the Mac (read only):

```sh
S=~/Library/Caches/switch-ios/tegra-qemu/src
git -C $S log -1 --format=%H
grep -rn "Requesting a system reset" $S/hw
F=$(grep -rln "Requesting a system reset" $S/hw | head -1); wc -l $F
grep -n "expir\|count\|SYSRESET\|PMCRESET\|INT_EN\|COMMAND\|UNLOCK\|ptimer_\|system_reset" $F
R=$(ls -dt out/emu/ios17-erista-* | head -1)
awk -F']' '{s=substr($1,2)+0; if (s>=9.0 && s<=21.3) print}' $R/kernel.log
grep -n "C7 core power-down\|SwitchHeartbeat\|SwitchWatchdog" $R/kernel.log
sed -n 50,70p $R/qemu-guest.log
```

OLED with the sensor wait passed (the check for item 3):

```sh
bazel run //tools/emu:check -- --kind=ios17 --board=oled --until userspace --hold 240 --sd <image>
grep -n "SwitchWatchdog\|SwitchHeartbeat" $(ls -dt out/emu/ios17-oled-* | head -1)/kernel.log
```

### WDT model source read, fix 0033 (2026-12-01, host verified only)

Source: tegra_qemu `1e835d58`, `hw/arm/tegra2/ppsb/timer/{wdt,timer}.[ch]` (the Mac's copy, patches through 0032). Findings:

- `tegra_timer_alarm` runs for every period of the source timer and calls `ptimer_set_limit(period, 1)` before `tegra_wdt_alarm`. The timer's own period becomes PERIOD microseconds after its first expiry, and each timer period counts as one WDT expiry.
- START sets `expiration_count = -1` and clears the status bits, but nothing makes the next expiry wait. START neither restarts a count nor lowers the interrupt line.
- Consequence for the heartbeat (TMR6 250 ms, PERIOD 48): the first TMR6 expiry after START, 0.25 s later, starts the four-step sequence and the system reset follows within a millisecond. Beats do not help. The model resets whatever the kernel does. The driver's contract is an interrupt at 11.75 to 12 s and a reset at 47.75 to 48 s, from Linux `tegra_wdt.c` (timer at a quarter of the timeout, PERIOD 1).
- Linux's own use (TMR5 5 s, PERIOD 1) resets at 5 s in the model, not at 20 s.
- Not explained by the source alone: the measured 12 s between the arm line (9.17 s) and the second banner (21.21 s). The model resets about 0.25 s after START, at about 9.42 s on that clock. Either the boot chain after a reset takes about 11.8 s of guest time before the new kernel prints its banner, or the stamp base is not the kernel's own. The last stamp of the first boot in `kernel.log` decides it: near 9.4 s means the model reset, near 21 s would mean it did not (command below).
- The timer's reset handler does not stop its ptimer. After a system reset the source timer keeps running and raises its line in the next boot. This is recorded, not fixed here.

Patch `tools/emu/patches/0033-tegra-wdt-counts-timer-periods.patch`: the WDT counts PERIOD expirations of its source timer from START (`tegra_wdt_timer_expired`), START starts the count at expiry 1 (status 1, as the reset value of the status field implies), and START lowers a raised interrupt or FIQ line. The `ptimer_set_limit` call is gone. Untouched: `pcr_read` suppression, the expiry actions, the timer's own behaviour. One assumption: expiry numbering. The model counted from -1, so the interrupt would have come at the second expiry; the driver contract and the 1-based status field say the first.

Host test `tools/emu/wdtmodel/wdtmodel_test.py` (real model files against stubs and a virtual clock; the ptimer stub follows QEMU's reload rules and is not QEMU). Before: 10 contract misses (heartbeat reset 0.2502 s with and without beats, Linux-like reset at 5 s). After: interrupt 12.0 s, reset 48.0 s, no reset with 4 s beats, START lowers the line, plain timer unchanged (10 raises in 1 s). Four mutants of the patch (no count reset at START, 0-based numbering, off-by-one period compare, no line lowering) fail the test.

What changes for the run: the first boot should now go past 21 s. If the beat thread still does not run, the interrupt at about 12 s reaches `switch_heartbeat_interrupt` and a `SwitchHeartbeat` panic names the class, which would be a real finding about one-core C7 wake. The SDMMC1 panic of the second boot is not shown to be related to the reset, and may disappear with it.

Mac, after merging:

```sh
bazel run //tools/emu:build
bazel test //tools/emu:wdtmodel_test
R=$(ls -dt out/emu/ios17-erista-* | head -1)
awk -F']' '{s=substr($1,2)+0; if (s>=9.0 && s<=21.3) print}' $R/kernel.log | tail -5
bazel run //tools/emu:check -- --kind=ios17 --board=erista --until userspace --hold 60 --sd <image>
bazel run //tools/emu:check -- --kind=ios17 --board=oled --until userspace --hold 240 --sd <image>
```

### M5 final result (Mac, 2026-12-01, patch 0033 build a3901b57)

Both boards pass M5 on the OLED-shaped emulator, host and Mac verified, nothing device verified.

| | Erista ADT (`--hold 60`) | OLED (`--hold 240`) |
| --- | --- | --- |
| Points | 16 of 16 | 15 of 15 |
| Exit, panic, pid 1 exit | 0, none, no | 0, none, no |
| `Darwin Kernel Version` in the log | 1 | 1 |
| Heartbeat armed | 9.83 s | 190.40 s (userspace watchdog off at 188.04 s, the sensor wait) |
| WDT reset request | none | none |
| SII files before and after | 3 of 3 identical | 3 of 3 identical |

Effect of 0033: the restart at 21 s and the SDMMC1 panic of the second boot are gone. The OLED arm at 190 s confirms the reading that the board decided only the order: the sensor wait ends the OLED's first connect 180 s later than the Erista's immediate "off". The SDMMC1 panic was a consequence of the WDT model reset, not an SD or GIC fault of the Erista ADT. `bazel test` needs `--strategy=TestRunner=local` for `wdtmodel_test` (2 of 2 pass).

### M6 investigation (code and saved results, 2026-12-01)

Observed on the Mac (`kernel.log` lines, not re-read here): Erista ADT 60 s: SpringBoard pid 26, backboardd pid 58, render-server and display.primary threads running, 59.9 swaps/s, 0 GPU timeouts, 0 underflow frames, 0 cpu-copies, no System Boot Complete. OLED 240 s: backboardd pids 323, 343, 363, 373, 378 and a wait on ReportCrash, SpringBoard pid 27 main thread 0 runs in the window, no System Boot Complete at 242 s.

What the code says:

- Screen capture exists. `report.capture` runs once at the end of every run that is still alive: `screendump` writes `screen.png` (what display controller A sends, windows blended), `pmemsave` writes `framebuffer.raw` of hekate's address 0xF5A00000 (not iOS's). Before `check --until gui` there was one frame per run, taken at the end, and `screen.txt` replaces it when QEMU has no screen. `framebuffer.png` is hekate's and says nothing about iOS.
- "Only launchd" is a detection limit. `points.userspace` reads `[pid(name)]` and `requested by:` lines only. SpringBoard, backboardd and the render server appear in the kernel's SwitchSched lines as `label[pid] ... N runs`, a form it does not match. They exist in the log, not in its summary. `gui.py` reads them.
- Those lines are DEVELOPMENT and DEBUG only. `SpringBoard.main` is watched only after RunningBoard sets it foreground (`switch_sched_role`), so a missing label is not a missing process. `render-server`, `display.primary` and the GPU pools are watched when backboardd names the thread.
- System Boot Complete is set by backboardd through IOPMrootDomain about 3 s after SpringBoard dismissed the boot logo (`switch_sched_boot_complete`, logged by SwitchSched as `System Boot Complete at N s`). "No System Boot Complete yet" with 59.9 swaps/s means the display is driven and SpringBoard has not got as far as dismissing the logo, or its main thread is blocked. Swaps say frames are submitted, not what they show.
- The two boards take different GPU paths. `SWITCH_FEATURE_GPU` gates `tegra_gm20b_probe` (`SwitchRootBoot.c`); the Erista row has no features, so no real accelerator is published. `SwitchAccelStub` publishes only with the boot-arg `switch-no-gpu`. The Erista run therefore has no `IOAcceleratorES`: QuartzCore's `CAMetalContextCreate` polls 300 times 100 ms (30 s) before it goes on, per the comment in `SwitchAccelStub.cpp`. A 60 s hold with Boot Complete not yet set agrees with that, but nothing in the log shown here proves the wait. The OLED run has the GM20B and Metal path on the emulator's GPU model, which executes methods and draws nothing, and backboardd crash-loops there.
- Separation: the OLED crash loop is the GPU model's and the OLED-shaped machine's, until an OLED run with `switch-no-gpu` says otherwise. It is no Erista finding. The Erista question is what happens on the path an Erista with `features=0` really takes: a 30 s accelerator wait and then the CPU renderer, or the stub with `switch-no-gpu`.
- Not proven: that Core Animation's CPU renderer produces SpringBoard's pixels at all (roadmap stage 9 lists it as a candidate). The emulator can show whether anything is drawn; it cannot show what the Erista's GM20B would do.

Verification design (`tools/emu/gui.py`, `check --until gui`, host tests only so far): eight points, each alone: `backboardd`, `render-server`, `display-active` (swaps), `springboard`, `springboard-ran` (main thread runs above 0), `boot-complete`, `pixels` (frame with a colour other than the commonest on at least 0.1% of pixels), `no-restart`. System Boot Complete and pixels are independent: a frame can be drawn long before Boot Complete, and Boot Complete can come with a black frame. Pixels does not mean the home screen; the saved `shot-<point>.png` frames are for a person to read. Without SwitchSched or display lines the points read `unobservable`, never `missing`. No 240 s runs: `--hold 60` or less, and the run stops 5 s after System Boot Complete.

Not changed: kernel, GUI drivers, `SwitchAccelStub` gating. A candidate for after the comparison below: publish the stub when the GPU feature is off, not only with `switch-no-gpu`. That is a driver change that needs a decision, and it touches OLED-shaped runs not at all (the GPU feature is on there).

Saved-run questions for the Mac (read only):

```sh
R=$(ls -dt out/emu/ios17-erista-* | head -1); O=$(ls -dt out/emu/ios17-oled-* | head -1)
ls -l $R/screen.png $R/screen.txt $R/framebuffer.png $O/screen.png $O/screen.txt 2>&1
grep -n "SwitchSched 1/2" $R/kernel.log | tail -3 | cut -c1-600
grep -n "exited -- exit reason" $O/kernel.log | head -12
grep -n "ReportCrash\|backboardd\|crash\|Abort\|EXC_" $O/kernel.log | head -20
grep -n "AGXAccelerator\|IOAcceleratorES\|Metal\|QuartzCore\|switch-no-gpu" $R/kernel.log | head
grep -n "DC A interrupts" $R/kernel.log | tail -2 | cut -c1-300
```

### M6 first GUI run and the frame capture fix (Mac, 2026-12-01)

Regression after d906ee229: 6 of 6 pass. Erista ADT with `switch-no-gpu` (`ios17-erista-20261201-101455`, `check --until gui`): backboardd pid 58, render-server, display swaps 1188 at 59.9/s, SpringBoard pid 26 with up to 389 runs in a window, no restart. `boot-complete` missing, `pixels` unobservable, exit 2.

Why no frame: every capture failed with `QMP screendump: GenericError: Enable PNG support with libpng for screendump`. The build never asked for libpng. This is a host build fault, not an undrawn screen: with no frame nothing about the pixels is known, and `gui.py` now says so (`unobservable`, with QEMU's reason, exit 5) instead of the exit 2 of a blank frame. Every earlier `screen.png` of every run was missing for the same reason, which is why the roadmap had no frame to read.

Fix (host tooling only): `libpng` in `BREW_FORMULAE`, `--enable-png` in the configure flags (so the cache key changes and an old binary is not reused; a ninja tree configured with other flags is configured again; the build stops if `config-host.h` has no `#define CONFIG_PNG`, with or without a value), `report.screendump` falls back to a PPM frame, and a frame counts only if QEMU wrote a non-empty file. Shots that failed are listed as not saved. `gui.py` reads PNG and PPM, reports when each point was first seen, and `bazel run //tools/emu:gui -- <run>...` judges saved runs.

Did `switch-no-gpu` reach XNU? Read from source, not shown by a run: the file is copied to the card's `switchroot/ios/bootargs.txt` (`boot.py`, 14 bytes for `switch-no-gpu` and a newline). U-Boot's script sizes it with `fatsize`, loads it to 0x8fe00000, `switch_boot_args_append` copies it behind the build's own boot-args in `LOAD_ARGS`, and the loader adds `switch-board=` after it. XNU's `PE_parse_boot_argn("switch-no-gpu", &int, 4)` finds a bare word and stores "1" (`bootargs.txt` words need no `=`, the token after it only matters if it starts with `=`). So the path is connected. It is not shown to have worked: `SwitchAccelStub` and `TegraGM20B` log nothing on this path, so the empty search of `kernel.log` for those names says nothing either way. The stub's effect is visible indirectly, in when the render server and Boot Complete appear relative to a run without it.

Open: whether Core Animation's CPU renderer drew anything. 389 runs of SpringBoard's main thread and 59.9 swaps/s say the display is driven and SpringBoard works; they do not say what the frames hold. The frames decide that.

## M6 second half: the logo, Boot Complete and the wait (Mac 2026-12-01, source read)

Mac result for `57d6e8141` (QEMU `866010d7e5e16364b3a2e54f`, libpng; qemu_test, gui_test, check_test 3/3 PASS; PNG capture works). Erista ADT, hold 60, one run each:

| | `switch-no-gpu` | no `switch-no-gpu` |
| --- | --- | --- |
| backboardd and render server | pid 58, 21.1255 s | 21.1295 s |
| display-active first seen | 31.4376 s, 1476 swaps, 59.9/s | 46.8076 s, 1139 swaps, 59.9/s |
| SpringBoard | pid 26 at 11.18 s, `SpringBoard.main` max 383 runs | pid 26 at 11.2856 s, max 278 runs |
| colours, off the commonest | 228, 1.29% | 227, 1.29% |
| System Boot Complete | missing | missing |

`shot-springboard.png` shows XNU text (`VM INITIALIZED`, `ARM_VM_INIT RETURNED AFTER STAGE 21`). `shot-display-active.png` and `screen.png` show the Apple logo with a partly filled white progress bar, rotated 90 degrees. No setup or home screen. Display-active came 15.37 s earlier with `switch-no-gpu`; one trial each, so this is not shown to be the cause.

### The logo is not evidence of user-space drawing

The logo and bar are drawn by the kernel's video console (`osfmk/console/video_console.c`, set up in `pexpert/arm/pe_init.c`). Nothing in this tree sets the bar. Its value comes from the sysctls `kern.progressmeter` and `kern.progressmeterenable`, which a user-space process writes (`IOPMrootDomain.cpp`, around lines 1251 to 1288). So a partly filled bar says some user-space process ran and wrote a value. It does not say backboardd or SpringBoard drew a frame.

The saved frame passes the current `pixels` check (more than one colour, 1.29% off the commonest) with the boot logo alone. The anti-aliased logo has hundreds of grey levels. So `pixels direct` today means "something other than one colour". It must not be read as M6 passed.

What the swap counter means: `stSwaps` is incremented in `retireSwap` (`NativeLegacyDisplay.cpp`), after the family's `completeCurrentSwap`. It counts swap requests that user space submitted and the driver retired. A blank swap solid-fills the framebuffer. So 59.9/s says a client submits swaps at the panel rate. It does not say they carry content. `cpu-copies 0` (first run) says no CPU copy into scanout happened, so the swaps were blank fills, direct scanout, or both; the saved lines do not separate these.

### System Boot Complete

Set when `IOPMrootDomain::setProperties` receives the key `System Boot Complete` (`IOPMrootDomain.cpp:1886`, `1937`), which queues `kPowerEventSystemBootCompleted` (`8017`). The handler runs `switch_boot_band_lift`, `switch_perf_hint` and `switch_sched_boot_complete`, which records the time that `SwitchSched` prints. The sender is user space (backboardd, about 3 s after SpringBoard dismissed the boot logo; from the earlier reading of the Apple side, not from a binary here). Nothing in the tree sends it, and it must stay that way: forcing it would hide whether SpringBoard finished.

So the missing line says: SpringBoard did not get as far as dismissing the boot logo, or backboardd did not get the request out. Which of the two is not in the saved logs.

### What SpringBoard.main waits on

The kernel already has the tool: `SwitchStall` (`kernel/switch/diag/stall.c`, `stall_frame.c`). One `os_log` line when SpringBoard's or backboardd's main thread is off core for `SWITCH_STALL_NS`: `SwitchStall: SpringBoard[pid] main thread 0x.. blocked N s ... ` with wait type, event, kernel continuation, user PC and LR (`dsc <unslid>` or `main+<offset>`), and the process that holds the special reply port or turnstile. The frame form is `SwitchStall frame: no present for N ms: ...`. The saved Mac runs have not been searched for these lines (the pasted summary did not include them). `SpringBoard.main` shows 278 to 383 runs in 60 s, so the thread does run, which is not the same as making progress.

`SwitchSched` prints the thread's runs only after RunningBoard sets it foreground (`switch_sched_role`), so the run count says RunningBoard was up.

### Init order (Apple side, general knowledge, not read from a binary here)

launchd, then daemons from the plists; backboardd (display, render server; QuartzCore creates its contexts); RunningBoard (process lifecycle, foreground roles); SpringBoard, which asks backboardd for a display and, when the first frame is ready, dismisses the boot logo. The observed order fits it: SpringBoard pid 26 at 11 s, backboardd pid 58 at 21 s. SpringBoard started before backboardd and so waits for it. That is the first thing the `SwitchStall` lines should confirm or refute: a SpringBoard main thread blocked on a Mach port whose receiver is backboardd.

### Did the CPU render switch happen?

Not shown. Indirect signs that exist without a driver change:

1. `SwitchSched 2/2` lists the render server's GPU threads. With no accelerator these threads are absent or idle.
2. The display statistics `gpu`, `gpu-copy`, `gpu timeouts` and `new maps`: with GPU composition these move, with CPU rendering plus direct scanout they stay near zero.
3. QuartzCore's accelerator search: without any accelerator it polls 300 times at 100 ms (30 s). With the stub the wait disappears. The saved times are consistent with that (display-active 15.37 s earlier), not proof.

What would prove it is a one-line development-only log in `SwitchAccelStub` start that prints when it publishes the accelerator. That is a driver change and needs approval.

### Splitting `pixels`

Design only, nothing implemented. Three classes, decided from the frame alone:

- `console`: every pixel is grey (R = G = B) and every non-background pixel lies inside the bounding box of the logo and bar (the middle of the screen, small). Includes the XNU text screen.
- `gui`: any non-grey pixel, or non-background pixels outside the logo box.
- `blank`: one colour.

A second, stronger signal is change: two frames some seconds apart that differ outside the bar's rectangle. The bar alone growing is `console`.

`pixels` becomes `direct` only for `gui`. `console` is reported as `console only` and keeps M6 open. This replaces the 0.1% share, which the logo already passes.

### Mac commands for the two saved runs

```
cd <repo>
ls out/emu | grep ios17-erista
R1=out/emu/<switch-no-gpu run>; R2=out/emu/<other run>
grep -h "SwitchStall" $R1/kernel.log | head -40
grep -h "SwitchStall" $R2/kernel.log | head -40
grep -h "SwitchSched 2/2" $R1/kernel.log | tail -2
grep -h " DC A interrupts" $R1/kernel.log | tail -2
grep -hi "accelerator\|Metal\|CAMetal\|AccelStub" $R1/kernel.log $R2/kernel.log | head -20
grep -h "System Boot Complete\|progressmeter" $R1/kernel.log | head
bazel run //tools/emu:gui -- $R1 $R2
```

The first two decide what SpringBoard waits on. The `SwitchSched 2/2` and display lines compare GPU activity between the two runs.

## M6: the two saved runs (Mac 2026-12-01 11:48 JST)

Read from `kernel.log` of both runs (`SwitchStall` and `SwitchSched` lines). Erista ADT, hold 60, one trial each.

| | R1 `ios17-erista-20261201-110006`, `switch-no-gpu` | R2 `ios17-erista-20261201-111327`, no `switch-no-gpu` |
| --- | --- | --- |
| SpringBoard main thread | pid 26, 0x10e | pid 26, 0x10d |
| waits that ended | logd 8.13 s (2.3 s), xpcproxy 10.15 s (2.4 s), lsd 14.24 s (3.7 s) | logd 7.97 s (2.2 s) |
| wait with no end line | 17.66 s: special reply port, receiver unknown | 13.16 s: backboardd pid 58 thread 0x160 in a semaphore wait (kernel continuation 0xfffffff00748a970), ended 42.43 s after 31.3 s; 44.35 s: waits on its own thread 0x14d by ulock, that thread in Mach IPC |
| backboardd.main | 23.27 s runnable, not run, until 35.77 s (14.5 s); again 2.2 s until 38.80 s | none reported |
| SpringBoard.main runs | 0 at about 41, 51 and 61 s | 278 at about 51 s, 0 at about 61 s |

Common to both: no GPU thread in `SwitchSched 2/2`; cpu-copies, gpu copies, new maps, gpu timeouts and underflow frames 0; about 60 swaps/s; no `SwitchCrash` line for SpringBoard or backboardd; no System Boot Complete.

### The 31.3 s wait and QuartzCore's 30 s accelerator poll (R2)

`SwitchAccelStub.cpp` records the poll: `CAMetalContextCreate` tries `IOServiceGetMatchingServices(IOAcceleratorES)` 300 times with `usleep(100000)`, so 30 s plus call overhead, inside a `dispatch_once` block. The facts that fit: the wait ended at 42.43 s, 42.43 minus 30 is 12.4 s, and backboardd pid 58 existed before SpringBoard blocked at 13.16 s (the 21.13 s time is only when `SwitchSched` first named its threads). A `dispatch_once` waiter blocks in a semaphore wait on the thread running the block, and the blocked thread 0x160 is in a semaphore wait. The facts that do not fit or are missing: nothing shows that 0x160 is a `dispatch_once` waiter or which thread sleeps; R1 has the stub and still shows a 31.4 s display-active, so the poll alone does not explain the 15.4 s gap between the runs (a full poll would give about 30 s); SpringBoard blocks for different reasons in R1. Not concluded.

What would decide it, from the saved R2 log: the begin line's `waits for` part (which backboardd thread, whether it is blocked in a sleep or on a lock, its kernel continuation unslid with `atos -o kernel.macho`), and from a new run the `SwitchAccelStub` lines (with the stub published, the 30 s wait should be absent from the same point).

### backboardd.main runnable, not run for 14.5 s (R1)

Read from source, no policy change made. `SwitchBootBand` (`osfmk/kern/switch_boot_band.c`) lowers only the processes named in `band_names` (daemons such as `mobileassetd`, `ReportCrash`, `analyticsd`), until System Boot Complete or 60 s of uptime. backboardd and SpringBoard are not in it, so the band does not hold backboardd.main back. The band is open at 23 to 38 s (no Boot Complete yet), and what it does to a thread it holds is to run it in the background bucket, which still gets a share of a busy core. So the candidates are other threads that ran for 14.5 s: the begin line carries the census of what each core ran and the end line the threads that ran most since the begin (`on a core since its first line`), both written by `SwitchStall`. Those two lines are in the saved R1 log and have not been read here. Whether the machine has one core in this run is not stated in the data given. No conclusion about priorities, the clutch scheduler or the band without them.

### SpringBoard.main at 0 runs late in both runs

R1: the wait that began at 17.66 s has no end line in the list given, and `SwitchStall` writes an end line at the first sample that finds the thread running again. A begin without an end, with 0 runs at 41, 51 and 61 s, fits one wait that never ended. It is an inference from a list that may be abridged. R2: 0 runs at 61 s after 44.35 s, with the in-process ulock wait begun at 44.35 s and no end named.

Can `SwitchStall` see a long wait? Yes: one begin line at 2 s, one end line when the thread runs again, nothing between. Two gaps remain:

- An idle run loop (a receive on a port set) is not a stall by design, so a main thread that is simply idle prints nothing, and cannot be told from one that is stuck. Added: `SwitchStall: SpringBoard[pid] main thread 0x.. idle in its run loop for N s (not a stall)` after 10 s parked and every 20 s while it lasts (`stall.h`, DEV/DEBUG). The scheduling policy is untouched.
- A special reply port wait with an unknown receiver gave no reason. Added to the same line when it is the case: `request not received, sync link N` (0 none, 1 port, 2 to 3 workloop, 4 reply sent), read from the port with the lock the code already takes.

### What was added (DEV/DEBUG only, host tested where it can be)

- `SwitchAccelStub`: `switch-no-gpu found|absent value N, publishing|not publishing the stub` on every start, and `published, N IOAcceleratorES visible to matching` after registering. A failure still panics. Not built here.
- `tools/emu/screen.py` and `gui.py`: frames sort into `blank`, `boot-logo`, `console-text` and `gui-candidate`; `pixels` is `direct` only for a candidate. Colour alone no longer counts: a green XNU diagnostic screen, an amber one and a coloured logo-sized splash are covered by tests (the splash is a candidate, by design). `accel-stub`, `cpu-render` (at most `implied`) and `springboard-wait` are new points. Thresholds are not measured on a home screen.
- Tests: `xnu_stall_test` three idle cases (run here with a hand-built g++ harness; the Bazel target is not run), `gui_test`, `check_test`, with mutants checked.

## M6: the diagnostic run (Mac 2026-12-01 12:27 JST, `16f55b98b`)

Host regression 3/3 PASS; kernel with the diagnostics built and booted in QEMU. Erista ADT, `switch-no-gpu`, hold 60, one trial.

- backboardd pid 58 and the render server at 12.3871 s; display-active at 21.7902 s (1927 swaps, 59.9/s); SpringBoard pid 26 at 22.1863 s; `SpringBoard.main` at most 1 run; no System Boot Complete; pixels missing (all 3 frames `boot-logo`, so the classifier read the logo as intended); cpu-render missing; no-restart direct; exit 2.
- `0.797 s` `SwitchAccelStub: switch-no-gpu found value 1, publishing the stub`: the boot-arg reaches XNU. `0.799 s` `published, 0 IOAcceleratorES visible to matching`.
- SpringBoard main thread: logd 2.3 s, xpcproxy 3.0 s, lsd (pid 106, thread 0x23b) 5.1 s, all ended. From 18.3 s a special reply port wait, seen at 20.43 s: `request not received, sync link 1`, the same user stack and reply port as the lsd wait; no end line and no idle line after it.
- backboardd.main runnable, not run: from 22.9 s for 12.8 s (ended 35.75 s), from 36.8 s for 6.0 s (ended 42.81 s).

### Why 0 visible right after registerService is not yet a mismatch

`getMatchingServices` (and so `IOServiceGetMatchingServices`, which calls it) lists a service whose state has `kIOServiceMatchedState` (`IOService.cpp:6182`). That bit is set at the end of the matching job (`IOService.cpp:5403`, after `findDrivers` and `probeCandidates`). `registerService` only sets the registered bit and queues the job on a config thread (`startMatching`, `_IOServiceJob::pingConfig`). So a count of 0 straight after it is what a job not yet run gives; a class or property mismatch would give the same 0 and stays possible. `IOServiceMatching("IOAcceleratorES")` matches by class through the metaclass chain, and the stub derives from it, so a class mismatch is not expected from the source. IOClass, IOProviderClass, IOName and IOClassMatch are not set on the stub; none is needed for a passive class match. The stub is attached and never started, so nothing binds it to a driver, and the job has no candidates to probe.

The job runs on a config thread behind earlier jobs (`_IOServiceJob::pingConfig`); whether earlier jobs held the threads at 0.8 s was not read, and nothing here shows it.

The diagnostic now answers it without sleeping the boot thread: a published and a matched notification installed before `registerService` (the handler runs on the config thread and logs the uptime, state bits and busy count), the state right after `registerService`, and thread-call probes 3 s and 33 s later with the count a matching lookup gives. The two facts are separate points in `gui.py`: `accel-registered` (the stub is in the registry) and `accel-matched` (what `IOServiceGetMatchingServices` lists). Whether user space can then use it is not observable from the kernel: only QuartzCore's behaviour, the length of the backboardd wait, shows that.

### Why the lsd wait and the last wait share a stack

A thread has one special reply port and reuses it for every synchronous XPC call, so the same port is expected. The same user frames mean the same call site ran again: the same synchronous request, sent to the same service. lsd answered it before (the owner line named lsd pid 106 thread 0x23b, "received the request"). At 18.3 s the request is queued and not received. That reads as lsd not taking it; it does not say why. The addresses are `dsc <unslid>`: they need the IPSW's dyld shared cache, which is not here, so the symbols are not resolved (Mac command below).

### What "request not received" means

`ipc_special_reply_get_pid_locked` returns the pid of the process that copied the send-once right out, which only happens when the request is received, so 0 means not received. The line was printed because the pid was 0, sync link state 1 (the reply port is linked to the destination port) and `port_receiver` named nobody on that destination. An unreadable state (lock held) prints `owner not read` instead and is not this case. Why the destination has no nameable receiver was not recorded: the port is dead, or its receive right is in transit or held outside a task. The line now says which (`receiver_note`). Not a conclusion about lsd.

### backboardd.main, cores and the run count

Not enough in what was pasted: the `runnable, not run` begin line carries `the other cores run cpuN ...` (every core the kernel saw, idle or the thread it ran) and the end line `on a core since its first line` with CPU time per thread. Both are in `kernel.log`. The QEMU machine definition (`tools/emu/machine.py`) passes no `-smp`, so the core count is whatever the model and the kernel bring up. `SpringBoard.main` max runs 383, then 1: that figure is the busiest 10 s window since the thread was first watched, and it is watched only after RunningBoard makes it foreground (22.19 s here, after it had been waiting since 18.3 s). The earlier runs had the order SpringBoard 11 s, backboardd 21 s; this run is backboardd 12.4 s, SpringBoard 22.2 s. The two earlier runs agreed to 4 ms (21.1255 and 21.1295 s) and this one is 8.7 s earlier, so the difference is not one trial's jitter, and not shown to come from the diagnostics (a few log lines at 0.8 s). Run the same test twice to see.

## M6: the third Mac run and the wait chain (Mac 2026-12-01 13:51 JST, `e7a5c2fd4`)

Run `ios17-erista-20261201-124159`, Erista ADT, `switch-no-gpu`, hold 60, one trial. Host regression 3/3 PASS, diagnostic kernel built.

- backboardd and render server at 20.8176 s; display-active at 29.1185 s (1801 swaps, 59.9/s); SpringBoard pid 26 at 11.0714 s; `SpringBoard.main` at most 373 runs; no System Boot Complete; `accel-registered` direct, `accel-matched` direct, cpu-render missing, springboard-wait direct, no-restart direct, exit 0 (a false pass, below).
- The stub: 802 ms registered 0, matched 0, busy 1, visible 0; 807 ms registered 1; 807 ms matched 1; 3804 ms and 33805 ms registered 1, matched 1, busy 0, visible 1. So the 0 right after `registerService` was the matching job not having run yet, as the source reading said, and the kernel side is done within 5 ms. Only the registry and matching are shown. That QuartzCore uses it, and that it then renders on the CPU, is not.
- SpringBoard main thread 0x10e: 14.14 s waits for lsd pid 100 thread 0x1f4, which is runnable; back after 3.5 s (15.67 s); 17.64 s waits for lsd pid 100 thread 0x24a, which is blocked in a ulock on a turnstile (lsd kernel continuation 0xfffffff00791a6dc); no later return. Same SpringBoard user stack as the earlier run's last wait (8 `dsc` frames, 0x1cb7841b0 first).
- backboardd.main was runnable, not run, for 19.1 s.
- `SpringBoard.main` max runs 1, then 373: the 1 was the run where backboardd came up first (12.4 s) and SpringBoard second (22.2 s, already blocked since 18.3 s). The three runs where SpringBoard came first (11 s, backboardd 21 s) gave 383, 278 and 373. Four trials, two start orders, so the order differs between boots of the same build. SpringBoard.main is watched only after RunningBoard sets it foreground, so a SpringBoard that is already blocked then has almost nothing to count. Not caused by the diagnostics as far as these four runs show; not proven either.

### Two judging faults, fixed

1. `shot-springboard.png` was classed `gui-candidate`. The screen is ours: `diagnostics/switch/SwitchVmDone.c` (`switch_diag_vm_done`) draws a band over rows 20 to 150 in `SWITCH_BACKGROUND`, then "XNU VM INITIALIZED" in `SWITCH_GREEN` and the stage line in `SWITCH_WHITE`, on a framebuffer nothing else has written (black). The band is a solid fill, which is why 49% of its box was filled and `TEXT_DENSITY` could not take it. Loosening a density threshold would also take real screens, so the classifier now names the source: a frame whose every colour is black or one of the four `SwitchDiagDisplay.h` colours is `kernel-diagnostics`, in either channel order (the header's value is ARGB or ABGR by scanout format, and the saved screen showed a brown band and a green marker, which does not settle it), in any rotation since colour does not depend on it. One extra colour makes it a candidate again, so a picture that borrows the palette is not excluded. Tests: the SwitchVmDone geometry in all four rotations and both orders, the red message variant, a green or white console in the palette, a one-pixel intruder, and two-colour bars with the band colour; mutants on the palette, its channel order, black and the red constant are killed.
2. `gpu_threads` took every thread on a line that contained `SwitchSched 2/2`, so a capture that joined 1/2 and 2/2 made SpringBoard.main, backboardd.main, display.primary and render-server look like GPU threads. Entries now belong to the last `SwitchSched N/2` marker before them, only part 2 counts, and `cpu-render` is refused only for GPU threads with runs above 0 (a listed idle thread does not refuse it). Tests: joined line with an empty 2/2, joined with a real thread, separate lines, runs 0, duplicate lines with different runs, and that part 1 still feeds pids and runs.

### The chain behind a ulock wait

`SwitchStall` followed one hop: the thread at the end of the waiter's turnstile chain. lsd thread 0x24a is that hop, and it is itself blocked in a ulock, so the kernel knew who holds the lock (the ulock's turnstile has an inheritor) and the line did not say. `stall_chain.c` (DEV/DEBUG, new) follows the owner's own wait, up to `SWITCH_STALL_CHAIN_HOPS` (4) further: `then waits for <process>[pid] thread 0x.. (<via>); it is blocked (pri N): ... its kernel ...; chain ends: <why>`.

- Locks: one thread lock at a time, at splsched; the next hop's thread is referenced under the current one's lock and the lock is dropped before the next is taken. Every wait queue, port and turnstile lock inside a hop is try-locked (the existing `switch_stall_owner_of`). A held lock ends the chain with `a lock on the way was held, the next owner was not read`.
- Lifetime: each hop holds a thread reference until `switch_stall_release`, which the existing paths already call.
- Stops, each named: the owner is on core or on a run queue; the wait names no owner (a ulock whose holder the kernel does not know, or a plain wait); the owner is a process or workqueue; the thread was terminating; a thread already on the chain (a cycle); the depth limit.
- Cycle and depth rules are in `stall.h` (`switch_stall_chain_check`) and tested on the host with mutants. The kernel part is not built here.
- A chain that ends in a cycle is reported as a cycle in the log; it is not called a deadlock. A wait that ends at a thread that is blocked on something with no owner says only that.

### Symbols for the saved stack and continuation

`dsc 0x...` is the unslid address in the shared cache (`pc - slide`, `stall.h`), so it needs the IPSW's cache. Neither the IPSW nor the cache is here, so nothing is resolved. On the Mac the repo already has `drivers/TegraGM20BMetal/corpus/tools/dsc_owner.py <dsc dir> <hexaddr>...` (the image whose segment covers each address; not run here). A symbol inside the image needs a tool that reads the cache's symbols; `ipsw dyld a2s` from blacktop/ipsw does it if installed (not checked here). The kernel continuation `0xfffffff00791a6dc` is unslid: `atos -o <kernel.macho of this build> -arch arm64e 0xfffffff00791a6dc`.

## M6: the fourth Mac run, the chain at work, and where the receive right can be (Mac 2026-12-01 15:02 JST, `36e1200a5`)

Run `ios17-erista-20261201-141444`, Erista ADT, `switch-no-gpu`, hold 60. Host tests 4/4 PASS (`gui_test`, `check_test`, `points_test`, `xnu_stall_test`), kernel and Erista package built.

- backboardd, render-server and SpringBoard first named at 10.3415 s; display-active 24.2938 s (2099 swaps, 59.9/s); `SpringBoard.main` at most 504 runs; `accel-registered` and `accel-matched` direct at 804 ms; pixels missing; cpu-render missing; boot-complete missing; no-restart direct. The three frames classed `kernel-diagnostics`, `boot-logo`, `boot-logo`: the screen classifier fix is confirmed on a real run.
- The wait chain ran on a real run. 9.14 s: SpringBoard pid 26 thread 0x10e, then xpcproxy pid 91 thread 0x184, then containermanager pid 65 thread 0x15e in a `mach_msg` receive on a port set, `chain ends: the wait names no owner thread`; SpringBoard back at 9.65 s (2.7 s). 13.20 s: lsd pid 104 thread 0x218 on a run queue at pri 47; back at 15.96 s (4.8 s). 18.04 s: a special reply port wait since 15.8 s, `request not received, sync link 1`, `its receive right is in transit or not held by a task`; no return. Same eight `dsc` frames as in the earlier runs. backboardd.main runnable, not run, from 21.50 s until 31.28 s (11.8 s).
- What this confirms: the walk crosses processes (SpringBoard, xpcproxy, containermanager), ends on a named reason, and the new `receiver_note` prints. It does not show what the last wait is. IPC, lsd or scheduler faults are not established.
- The GPU thread fix is not measured on a real run: with pixels missing, `cpu-render` returns before it looks at GPU threads. Host tests only.

### Where a special reply port's request can sit

`port_receiver` named nobody for the destination port. In this tree (`ipc_port.h`) a port is in one of four states: dead (`!ip_active`), in a space (`ip_receiver_name != 0`, `ip_receiver` is that space), in transit (enqueued in a message, `ip_destination` is the port the message is queued at, and holds a reference to it) or in limbo (`ip_destination == NULL`, the receive right is between a send and an enqueue inside the kernel). `ip_get_receiver` returns the space only for the first. A space has no task (`is_task == NULL`) only for the two special spaces: `ipc_space_kernel` (kernel object ports) and `ipc_space_reply`. So the note "in transit or not held by a task" covers, as the code stands, three different things: in transit, in limbo, or a kernel or reply space. They are separable from the same fields by `ip_in_transit`, `ip_in_limbo` and `ip_receiver == ipc_space_kernel` under the port lock the code already try-locks.

Which one matters: a kernel object port answers inside `mach_msg` and a synchronous requester does not sit in a special reply wait on it, so that case is unlikely; limbo is a window inside one kernel call. In transit is a state that can last: the receive right of a service's port is in a message nobody has received. That is how a launchd-style check-in leaves it until the service receives the reply. So one reading is that the service has not yet received its own check-in reply and the requests queue at a port that has no receiver yet. It is a reading from the state names, not an observation: nothing here shows which service, or that lsd is it.

What would show it, as a design (not implemented, no change in this commit): for the in-transit case follow `ip_destination` (the port the message carrying the receive right is queued at; the header says it holds a reference) with the same try-lock and depth limit, and print that port's receiver (`the receive right is in a message queued at <process>[pid]`). That names who has to dequeue it. It belongs in `stall_chain.c` since `stall_snapshot.c` is at 475 lines.

### Symbols for the eight addresses

`dsc 0x...` is `pc - sr_slide` (`switch_stall_user_where`), the address in the cache's own address space, which is what the cache's mappings and image segments are written in. The OS cryptex that holds the cache is, per `drivers/TegraGM20BMetal/check-dyld-cache-imports.py`, `vendor/unixnu-qemu/.cache/firmware/target-volumes/044-76034-038.dmg`, cache directory `System/Library/Caches/com.apple.dyld`. `drivers/TegraGM20BMetal/corpus/tools/dsc_owner.py <dir> <hexaddr>...` prints the image and `segment,section` that cover each address. A symbol name inside the image needs more than that script gives; `ipsw dyld a2s` (blacktop/ipsw) does it when installed and is not run here. The image alone already says which library the stack is in. The commands are in the task below.

### Is hold 240 a fair next comparison?

Not yet, and not as a pair. Four runs show the same shape: SpringBoard is waiting on an lsd request from 15.8 to 18.3 s and never returns in the remaining 40 s or more. A longer hold would tell whether something times out (an XPC or LaunchServices timeout can be tens of seconds), which is worth one run. As a comparison of two 240 s runs it is weak: two start orders occur (SpringBoard first in three runs, backboardd first in one) and the runs differ by 8 to 9 s in when backboardd appears, so a single pair mixes order and configuration. If it is run, it is one run, with the chain diagnostics already in, after the symbols say what the stack is, and the first-seen times of SpringBoard and backboardd must be recorded with it. The frozen items stay frozen.

## M6: what the SpringBoard stack is (Mac 2026-12-01 15:36 JST)

The shared cache of the 17.7.11 (21H461) OS cryptex was found at `bazel-out/darwin_arm64-fastbuild/bin/ipsw/21H461_system_cryptex/044-76034-038.dmg` under the Bazel output base (the `vendor/unixnu-qemu/.cache/...` path in the `check-dyld-cache-imports.py` docstring is not where it is now), from `~/Downloads/ioswitch-build/iPadOS17.ipsw`. `ipsw` 3.1.756 resolved all eight addresses. Its ObjC pass ended with `unexpected EOF`; the 12,961,349-symbol cache `~/Library/Caches/switch-ios/symbols/21H461-arm64.a2s` was written, and the Objective-C method names resolved.

| frame | symbol |
| --- | --- |
| 0x1cb7841b0 | `_mach_msg_overwrite` +492 |
| 0x1cb783fb8 | `_mach_msg` +20 |
| 0x18f56df34 | `__dispatch_mach_send_and_wait_for_reply` +524 |
| 0x18f56e2dc | `_dispatch_mach_send_with_result_and_wait_for_reply$VARIANT$mp` +56 |
| 0x1dd673df0 | `_xpc_connection_send_message_with_reply_sync` +256 |
| 0x186e80d10 | `_NSXPCCONNECTION_IS_WAITING_FOR_A_SYNCHRONOUS_REPLY` +12 |
| 0x186e7d528 | `-[NSXPCConnection _sendInvocation:orArguments:count:methodSignature:selector:withProxy:]` +2024 |
| 0x186eecb10 | `-[NSXPCConnection _sendSelector:withProxy:arg1:]` +112 |

What this shows: the SpringBoard main thread is in a synchronous NSXPC call, inside `mach_msg` waiting for the reply, which agrees with the kernel side (a special reply port wait). `_NSXPCCONNECTION_IS_WAITING_FOR_A_SYNCHRONOUS_REPLY` is a frame NSXPC puts on the stack for exactly that state. The same eight addresses came from the 12:27, 13:51 and 15:02 runs.

What it does not show: the destination service, the selector, the request, or who sends the reply. The kernel side named lsd as the owner in earlier waits of the same thread; the last wait of the 15:02 run was "request not received", so that wait's peer is not established. Nothing here says deadlock, an IPC fault or a scheduler fault.

### Callers above `_sendSelector:withProxy:arg1:`

`switch_stall_put_user` copies in the frame-pointer chain with a bound of `STALL_UFRAMES` (8, `stall_snapshot.h`). Exactly eight frames were printed, so the chain was cut by the bound, not ended; the frames above, which name the caller (the SpringBoard code that makes the request), were not read. The existing source gives two ways, both a change to the diagnostics and so not made now:

1. Raise the bound. The line is capped at `STALL_LINE` 900 characters (under the 1 KiB `os_log` record) and already carries the wait, the owner, the chain and the kernel frames, so the extra frames do not fit in it; they would go in a second line of the same stall (`SwitchStall: SpringBoard[pid] user frames continued: ...`) with the same address form (`dsc <unslid>`, `main+<offset>`).
2. `threads.c` and `frames.c` only walk kernel frames, and the real-device wake stackshot (`tools/deploy/pull_logs.py`) is a real-device path, excluded.

With the cache now resolvable, a second line of 16 more frames per stall would be enough to name the SpringBoard caller.

### A hold 240 run to see whether the wait ends

Purpose: whether the wait ends by itself (a timeout or a slow peer), and what changes if it does. Not a performance comparison; one run, one configuration; no pairing with another configuration.

Run (existing kernel, nothing rebuilt): `bazel run //tools/emu:check -- --kind=ios17 --board=erista --until gui --hold 240 --timeout 1800 --bootargs "switch-no-gpu"`. `--hold` is guest seconds; `--timeout` is wall seconds (default 600) and must cover the whole run. The Erista heartbeat arms at about 9.8 s and a 240 s hold has passed on the OLED board, so the watchdog is not the limit.

Observe, from `kernel.log`, `gui.json` and the frames:

1. The SpringBoard wait: the begin line of the last wait (its time T0), whether an end line follows (`ran again ... after N s`), and any `idle in its run loop` line after it. The `springboard-wait` point prints the last SwitchStall line.
2. `System Boot Complete at N s` in a `SwitchSched 1/2` line.
3. Restarts: the `no-restart` point (a new pid for SpringBoard, backboardd or lsd), and any `SwitchCrash` line.
4. Screen: `shot-display-active` against `screen.png` and their kinds (`kernel-diagnostics`, `boot-logo`, `gui-candidate`).
5. With it, the first-seen times of SpringBoard and backboardd (the start order), so the run is not read against another order.

How to read it:

| observed | reading |
| --- | --- |
| end line for the lsd wait at T1 | a delayed reply; T1 - T0 is its length. Next: what ran in lsd meanwhile (its `SwitchStall` chain). |
| no end line, the same stack, no restart, no Boot Complete | the wait is not bounded by 240 s here. Next: the in-transit chain and the deeper user frames above. |
| a new pid for SpringBoard or lsd | something killed it; read its `SwitchCrash` line and the reason before anything else. |
| Boot Complete appears | the pixels question becomes the next one (is a frame a candidate). |
| the wait ends and SpringBoard stops again at another wait | record both, as a new chain; do not read it as progress. |

## M6: the hold 240 run, and what the first wait did (Mac 2026-12-01 16:08 JST, `0d2bc4b17`)

Run `out/emu/ios17-erista-20261201-154228`: `check --until gui --hold 240 --board erista --bootargs "switch-no-gpu"`, one run, existing kernel. This is one trial; it says what can happen, not how often.

| point | value |
| --- | --- |
| SpringBoard pid 26 first seen | 12.1679 s |
| backboardd pid 58, render-server | 22.1443 s |
| display-active | 19.2828 s, 16327 swaps, at most 59.9/s |
| SpringBoard.main most runs | 359 |
| accel-registered, accel-matched | 803 ms |
| no-restart | direct |
| pixels, cpu-render, boot-complete | missing |
| exit | 2 |

The first long wait ended in this run. SpringBoard main entered the synchronous NSXPC wait (Foundation) at 16.7 s and came back at 191.072904 s, after 174.3 s. The pid and thread id are the same as before the wait, and `SwitchSched` shows 99 runs near 192 s. So in this trial the wait was not permanent. The 60 s runs ended before 191 s and are not contradicted.

It did not end the stall. From 191.4 s the main thread waits in a different synchronous XPC call, and at 192.618610 s the chain printed `request not received, sync link 4`. Boot Complete did not appear, pixels stay missing (no saved frame was a candidate), and nothing here shows GPU submit or CPU rendering.

Frames of the second wait, resolved with the cache from the 15:36 entry (three of the eight were reported):

| frame | symbol |
| --- | --- |
| 0x19f47c498 | `-[BSXPCServiceConnectionMessage _sendSynchronously:]` +392 |
| 0x19f4965a4 | `-[BSXPCServiceConnectionMessage sendSynchronouslyWithError:]` +176 |
| 0x19f47ba60 | `___80+[BSXPCServiceConnectionProxy createImplementationOfProtocol:forClass:withName:]_block_invoke` +2004 |

All three are in BoardServices. The service name and the request are not known: the proxy block is generic over protocol and name, and the walk is still cut at 8 frames. Nothing here says which service answers.

Also seen: backboardd runnable 20.0 s and later 4.1 s (from about 195 s) and both ended; many application container operations; `LaunchServices-5028-v2.csstore` mmap lines near 198 s; a Bluetooth daemon crash (not examined; a crash in Apple code is our contract to find, so its report is the next thing to read, not noise); SD err 0; CPU copies 0.

### `sync link 4` and `request not received` (XNU 10063 source)

Read in `osfmk/ipc/ipc_port.c`, `ipc_right.c`, `ipc_pset.c`, `ipc_tt.c`, `mach_msg.c`, `ipc_kmsg.c`. 12377 has the same values and the same transitions.

State 4 is `PORT_SYNC_LINK_NO_LINKAGE`. The header says "message sent to special reply port, do not allow any linkages till receive is complete". The code reaches it from these places only:

1. The server copies out the send-once right in `ipc_right.c` with `IPC_PORT_ADJUST_SR_LINK_WORKLOOP`. If the receiving kqueue has no turnstile (a plain `mach_msg` receive), `filt_machport_stash_port` reports no linkage.
2. A workloop knote that stashed the reply port is dropped while the port still points at it (`ipc_pset.c`, "neuter the linkage").
3. The client thread unbinds its reply port (`ipc_tt.c`, `IPC_PORT_ADJUST_UNLINK_THREAD`).
4. The send-once right is released unused (`ipc_port_release_sonce_and_unlock`, `IPC_PORT_ADJUST_RESET_BOOSTRAP_CHECKIN`).

Nothing sets it when a reply is sent. Sending only sets `ip_srp_msg_sent`, and only in DEVELOPMENT or DEBUG kernels. The client's own receive completion (`mach_msg_receive_results_complete`) sets the state back to 0.

The pid shown by "received the request" is `ip_pid`. It is written only on the transition from state 1 (port) to 4, with `pid_from_task(current_task())`, and cleared on 4 to 0. Both lines then follow:

- State 4 with a pid: the transition was from state 1. In path 1 the current task is the receiver, so the pid is the receiver. In paths 3 and 4 it is whoever unbound or released, which can be the client itself.
- State 4 without a pid (our case): the port did not come from state 1. The likely source is path 2 or a workloop stash that was dropped, which is a workloop server whose knote ended before the client finished receiving. `pid_from_task` returning 0 would give the same line and cannot be ruled out from the log.

So `request not received` is a statement about our diagnostic (no pid recorded), not about the port. State 4 here is consistent with the server having taken the request through a workloop and the linkage having been closed since, and it does not say a reply was sent.

What "reply sent" guarantees: nothing. Our label `4 reply sent` is wrong. It should read `4 no linkage allowed until the client receives`, and 5 (`PORT_SYNC_LINK_RCV_THREAD`, bootstrap check-in) is missing from the legend. A reply may have been sent (the client has not yet run its receive completion), or the server dropped the right, or the thread unbound. Which one cannot be read from the state. In a DEVELOPMENT kernel `ip_srp_msg_sent` and `ip_srp_lost_link` (read under the port lock we already hold) would separate "a message was sent to this port" from "the link was lost before one was". Design only at that point; the label, the two bits and the receive right states were approved and are in the 17:09 entry.

What state 4 does not say: that the server is stuck, that a reply is missing, or that there is a fault in IPC. The client was still blocked at that moment.

### LaunchServices and the 174.3 s wait

What the log shows: the first wait was a Foundation NSXPC call; earlier runs named lsd (pid 100/104/106) as its peer, with lsd threads blocked or runnable; after the wait ended, application container work and a `LaunchServices-5028-v2.csstore` mmap appear at about 198 s. A LaunchServices database is built or opened by lsd.

What can be said: the wait and the database work are plausibly related, because the one process SpringBoard waited on is the one that owns that database. What cannot be said: that the wait was the build, or that lsd was busy at all for 174 s. The container lines were reported without their times against 16.7 s and 191.07 s; a line before 191 s and one after are different findings. The csstore mmap at 198 s is after the return, so it is not the end of the wait.

To decide, from the saved run only:

1. Times of the first and last container lines and the first csstore line, against 16.7 s and 191.07 s.
2. lsd's `SwitchSched` rows and its `SwitchStall` begin and end lines between 17 s and 191 s: runs growing (it was working, slowly) or flat (it was waiting too).
3. Which lsd thread the second `waits for` line names, and whether lsd made progress before 191.07 s.

Under the emulator, a single core and an SD that is slower than a real one would stretch such work; that makes a long first launch plausible and is not evidence.

### One hold 600 run

Purpose: whether the chain of waits goes on, ends, or gets to Boot Complete. Same limits as the 240 run: one trial, existing kernel, nothing rebuilt, no comparison with another configuration.

Command: `bazel run //tools/emu:check -- --kind=ios17 --board=erista --until gui --hold 600 --timeout 7200 --bootargs "switch-no-gpu"`.

`--hold` counts guest seconds after Early boot complete, so the guest run is about 600 s plus the boot (about 25 s here). Wall time is not recorded for the 240 run in this repository: read the `reached gui after N s wall` or `TIMEOUT` line of that run, and expect about 2.5 times its N. The 7200 s timeout is a ceiling, not a target: a run that finishes early stops early, and a timeout that is too short throws the whole run away.

Read from `kernel.log` and `gui.json`:

1. Every SwitchStall begin and end line of SpringBoard, in order, with times: the sequence of waits (service, symbol of the top user frames, `sync link`), not their lengths.
2. `System Boot Complete` in a SwitchSched line, and its time.
3. New pids (`no-restart`), `SwitchCrash` lines, and whether the Bluetooth daemon comes back.
4. Frame kinds at display-active and at the end, from `gui.json`.
5. First-seen times of SpringBoard and backboardd.

| observed | reading |
| --- | --- |
| more waits end, and another begins each time | the chain goes on; record each; no progress claim |
| a wait that does not end to the end of the hold | not bounded by 600 s here |
| Boot Complete | the next question is whether any frame is a candidate |
| new pids for SpringBoard or backboardd | read the `SwitchCrash` line first |
| frames change class | record which frame, and when relative to a wait end |

## M6: the hold 600 run and the diagnostics that follow (Mac 2026-12-01 17:09 JST, `893dcad45`)

Run `out/emu/ios17-erista-20261201-163113`: `check --until gui --hold 600 --timeout 7200`, one run, existing kernel, 27 min 25.11 s of wall time (about 2.6 wall seconds per guest second, so the 7200 s timeout was far above need). One trial.

| point | value |
| --- | --- |
| SpringBoard pid 26, backboardd pid 58 and render-server | 11.4038 s, 21.4336 s |
| display-active | 25.1615 s, 44176 swaps, at most 59.9/s |
| SpringBoard.main most runs | 377 |
| accel-registered, accel-matched | 801 ms |
| pixels, cpu-render, boot-complete | missing |
| no-restart | direct |
| exit | 2 |

### The two waits, against the 240 s run

| | hold 240 | hold 600 |
| --- | --- | --- |
| first wait (Foundation NSXPC) starts | 16.7 s | 15.7 s |
| first wait ends | 191.072904 s | 189.903735 s |
| length | 174.3 s | 174.1 s |
| second wait (BoardServices) starts | 191.4 s | 190.0 s (seen 191.411733 s) |
| second wait ends | not seen | not seen: SpringBoard.main 0 runs at 605.123982 s |

The second wait has the same eight frames in both runs and `sync link 4` with no pid. In the 600 s run it had lasted at least 415 s when the run ended. That is longer than the first wait ended up lasting, so whatever freed the first wait did not free this one. Observation only.

The 174 s repeating is not evidence of a timeout. The emulator runs with `-icount shift=0`, so guest time follows instructions executed (`tools/emu/README.md`): the same CPU work takes the same guest time on every run. Two readings fit equally well and the log has not separated them:

1. a timeout or retry interval of about that length in some daemon or in the XPC stack (the start moved by 1.0 s and the end by 1.17 s, which fits a fixed length from the start);
2. a fixed amount of work in the peer, such as LaunchServices registering the applications and building its database, which costs the same instructions each time.

What separates them, from the saved log: the peer's CPU between 16 s and 190 s. If lsd (or whichever process the first wait named) was running, the work reading is the one to follow; if every thread of the system was idle for most of it, a timer is. The other cores' census lines in `SwitchStall` (runnable cases) and the `SwitchSched` rows for that process give it. Not read here: the run directory is on the Mac.

### New in this run

| time | line |
| --- | --- |
| 354.288361 s | iconservicesagent[102] exit reason namespace 2 code 0xb |
| 354.736208 s | signal 11, exception 1, code 1, subcode 0, pc 0x0, lr 0x19892eac4, far 0x0, esr 0x82000005, slide 0x1234000 |

Namespace 2 is `OS_REASON_SIGNAL` (`bsd/sys/reason.h`) and 0xb is SIGSEGV, so the first line is the same crash as the second. `esr 0x82000005` decodes as EC 0x20 (instruction abort from a lower exception level) with IFSC 5 (translation fault, level 1), which fits an instruction fetch from address 0. That says what the CPU did and not why a call went to 0.

bluetoothd also crashes repeatedly with reason 1201. It is a separate problem, recorded as reported: the namespace, the signal (if any), the count and the interval are not in hand, and 1201 is not a value this tree names, so nothing is read into it. Next for it: the `SwitchCrash: bluetoothd` lines of this run (namespace, code, payload), how many, and whether launchd's respawn throttle is visible.

### Diagnostics added (DEV/DEBUG, no change to IPC, scheduling, GPU or user space)

1. **More user frames.** The first `SwitchStall` line keeps its 8 frames and its text. A second line follows when the chain goes on: `SwitchStall: <name>[pid] thread 0x.. more user frames: frames after the first 8: <up to 16 more>; the walk ends at <why> after N frames`. It is written only when there are frames to show or the walk stopped in an abnormal way. The same line follows a `SwitchCrash` line (`SwitchCrash: <name>[pid] more user frames: ...`). The walk is `switch_stall_walk_step` in `stall.h`, so its rules are the ones the tests run:
   - a frame pointer that is 0 ends it (the outermost frame), as does a return address of 0;
   - an unaligned pointer, one at or above 2^48, an unreadable record, a next pointer not above the last (a loop of any length) and one more than 16 MiB above the last each end it, with that reason printed;
   - the 8 frames of the first line are what the old loop printed on every chain that is not abnormal (tested against a copy of the old loop).
   The reads are the same `copyinmap` of 16 bytes on a thread call or in the crashing thread's own context.
2. **Sync link legend.** `sync link 4 NO_LINKAGE`, by `ipc_port.h`'s names for all six values and `unknown` otherwise. A `_Static_assert` ties the values to `PORT_SYNC_LINK_*`, and a host test reads both trees' `ipc_port.h` for the names and the count.
3. **No pid, said as such.** `no receiver pid recorded for the request, sync link N NAME: <where the receive right is>;`. The owner line, when a pid is recorded, now reads `(the pid recorded when the link closed, the receiver in the usual case)` instead of `received the request`, since `ip_pid` is the task that closed the link and that is the receiver only on the copyout path (see the 16:08 entry).
4. **The reply port's own bits (DEVELOPMENT or DEBUG kernels).** `reply port: a message was sent to it yes|no, its link was lost yes|no;` from `ip_srp_msg_sent` and `ip_srp_lost_link`, read in the same try-lock the sync link state is. `msg sent` is set when anything is queued to the port and cleared when the client finishes a receive, so yes while the client is still blocked says a reply (or a message) is queued and not yet taken.
5. **Where the receive right is.** Dead, held by a task, in transit, in limbo, in the kernel's space, in the reply space, in a space with no task, and none of these, from the port's own state (`ip_in_transit`, `ip_in_limbo`, `ipc_space_kernel`, `ipc_space_reply`, `is_task`). For a port in transit one more level is read: `ip_destination`, try-locked, which says who receives the port the carrying message is queued at, or where that port's right is.

A crash at pc 0 used to print no user frames at all (`pc == 0` meant "no user state"). A crash line now sets `user_regs`, so `user pc 0x0 lr dsc 0x.. , frames ...` is printed and the second line follows.

Lock order and lifetimes: the thread lock is held first (at splsched); every port lock after it is try-locked, the special reply port, then its sync inheritor port, then (in transit) that port's destination, released in reverse order. The destination holds a reference while the port stays in transit and the port stays so while its lock is held. A held lock sets `locked` or `transit_locked` and the line says so. Nothing is retained after the locks drop except the strings and numbers copied out. The line cap (900 characters, under the 1 KiB `os_log` record) now holds more text; a line that does not fit is cut at the end and the second line carries the frames.

Checks run here: `xnu_stall_test` built by hand (the Bazel target was not run): 20 tests, and 14 mutants of the new rules (each comparison of the walk, the end names, the odd test, the receiver order, a state's value and name) all killed. `stall_user.c` compiled against stub headers only (syntax); `stall.c`, `stall_snapshot.c`, `crash.c` were read, not compiled, and no kernel was built. The emulator python tests (109) pass, with new cases that a frames line is not a stall line for `springboard-wait` and changes no `dispatch` verdict. `stall_snapshot.c` is 504 lines after moving the user-address code into `stall_user.c`.

### Reading the iconservicesagent crash (design; nothing run)

The pc is 0, so the faulting instruction is not a place in any image. What is known is the caller: `lr` 0x19892eac4 minus the slide 0x1234000 is cache address `0x1976faac4`, and the call is the instruction before it, `0x1976faac0`.

1. Which image and symbol: `dsc_owner.py <cache dir> 0x1976faac4` for the image, and `ipsw dyld a2s` with the options used for the eight stack addresses, for `0x1976faac4` and `0x1976faac0`.
2. What the call was: disassemble at `0x1976faac0` (`ipsw dyld disass`; its address option is not checked here). A `blr xN` (or `blraa`/`blrab`) names the register; its value at the crash is the `x` line of the `SwitchCrash: iconservicesagent` register dump, which must be 0. The instructions before it show where xN was loaded from: a vtable or struct field (`ldr x8, [x0, #off]` makes x0 the object and `off` the member), a stub or GOT slot, or a block's invoke pointer. A dyld-bound GOT slot that is 0 is a weak import the cache does not have on this system; a vtable or block field that is 0 is a callback never set.
3. Who called that: the second frames line this change adds (needs a rebuilt kernel and one more run). With `lr` and the first frames the call chain is two or three deep already; the extra 16 give the rest.
4. Which contract it might be: the function around `0x1976faac0` and its caller say what it was doing (icon rendering, a service lookup, a plist). Per the project rule, a crash in Apple code is a contract we do not meet (a service, a sysctl, an entitlement, a file, a framework symbol), so the target is that contract and not the crash.

The two crashes (iconservicesagent, bluetoothd) are not tied to the SpringBoard waits by anything in hand.

## M6: the check-in, and what the reply port's bits say (Mac 2026-12-01 17:57 JST, `0fe68c98f`)

The Mac regression tests passed 4 of 4. One hold 240 run on the new kernel gave the extra IPC lines and four more user frames.

### The first wait, seen from the destination

The Foundation NSXPC wait (about 171 s this time) printed, for the port the request is queued at: its receive right is in transit, in a message queued at a port that lsd[97] receives. `reply port: a message was sent to it no, its link was lost no`. SpringBoard resumed after 171.4 s.

Read plainly: the service port the request went to was not held by any task. Its receive right sat in a message in lsd's queue, and the request waited behind that. lsd had to dequeue that message before it could serve anything on the port. That agrees with the earlier lsd chain (lsd blocked, then running again) and says what lsd had not done: take one particular message. What the message is is not shown. A reply that carries a service's receive right to its daemon is how a bootstrap check-in answers, which would fit, and nothing here shows it. Why lsd took 171 s to get to it is the open part, and the 174 s question of the 15:36 entry (timeout or work) is still open.

### The second wait, and the frames above it

BoardServices wait: `sync link 4 NO_LINKAGE`, `a message was sent to it no`, `its link was lost yes`; no return seen. The four frames after the first eight, resolved with the cache:

| frame | symbol |
| --- | --- |
| 0x18f692858 | `-[BKSSystemShellService _checkIn]` +264 (BackBoardServices) |
| 0x1a70f85c0 | `_FBSystemShellInitialize` +692 (FrontBoard) |
| 0x1cfa38d60 | `_SBSystemAppMain` +5088 (SpringBoard) |
| 0x1a945e228 | `start` +1520 (dyld) |

Whole path: dyld `start`, `SBSystemAppMain`, `FBSystemShellInitialize`, `-[BKSSystemShellService _checkIn]`, `BSXPCServiceConnectionProxy` and `BSXPCServiceConnectionMessage`, `xpc_connection_send_message_with_reply_sync`, libdispatch, `mach_msg`. SpringBoard's main thread is inside the system shell check-in at startup, waiting for a synchronous reply. Not known: the service name, the protocol, the selector, the request, and which process answers. The first wait (the lsd one, from 15.7 s) had its callers above the 8th frame unread, so whether it was under the same startup path is not known; this one began at about 190 s.

### Every route that sets `ip_srp_lost_link` (xnu-10063)

The bit exists only in DEVELOPMENT and DEBUG kernels. It is written in one place: `ipc_special_reply_port_lost_link` (`ipc_port.c`), called from `ipc_port_adjust_special_reply_port_locked` when the new link state is NO_LINKAGE and the caller passed `IPC_PORT_ADJUST_SR_ENABLE_EVENT`. One caller passes that flag: `filt_machport_turnstile_complete_port` (`ipc_pset.c`), for a special reply port that still points at the knote being completed. The bit is set only if `ip_srp_msg_sent` is still 0 then. The port must be in state WORKLOOP_KNOTE (state ANY returns early) and the knote must be the one it was stashed on.

`filt_machport_turnstile_complete_port` is reached from four places:

| route | when |
| --- | --- |
| `filt_machport_touch` with `EV_ENABLE` | a receive knote is re-enabled after a delivery; the usual end of one request's handling in a libdispatch or XPC server |
| `filt_portdetach` | the receive right's knote is detached |
| `filt_psetdetach` | the port set's knote is detached |
| `filt_wldetach_sync_ipc` (called from `kern_event.c`) | a workloop's sync wait knote is detached |

Cleared by: `ipc_special_reply_port_bits_reset` when a thread binds a special reply port (`ipc_tt.c`), and by `mach_port_special_reply_port_reset_link`, which libsyscall's `mach_sync_ipc_link_monitoring_start` and `_stop` call (read and clear). `ip_srp_msg_sent` is set by `ipc_kmsg_send` for any message queued to a special reply port (a reply, or a send-once notification the kernel sends when the right is destroyed unused) and cleared when the client completes a receive.

What `lost yes, sent no, state NO_LINKAGE` says, with these routes:

- The port was linked through a workloop knote (state 2). That is the pattern of a server that received the request on a kqueue with a turnstile.
- A knote completion happened for it, most plausibly the re-enable after the handler returned, while nothing had been queued to the reply port.
- So the server took the request, finished that event, and as of the observation had neither replied nor dropped the reply right (destroying it would have queued a notification and set `sent`). The reply right is still held, by that server or by something it handed it to, or sits in a message.
- This is the normal shape of a reply sent later from another queue. Alone it is not a fault. It also fits a reply that waits on something that is not ready.
- It explains why no pid is recorded: the pid is stashed only on the transition from state 1, and this port came from state 2.

What it does not say: which process the server is. The knote completion ran in the server's context, and the kernel did not keep that pid. Not shown: that backboardd is the server.

### What to do about the receiver, design only

Routes, from cheapest and safe to the one that needs approval:

1. Static (Mac, below): the service name from `_checkIn`'s own code, then the launchd job that declares it (a `MachServices` key in a LaunchDaemons plist of the OS cryptex). That names the process by what the system says, with no run.
2. From a saved run: backboardd's own lines when the wait began: its main thread's `SwitchStall` begin, idle or runnable lines, and the `SwitchSched` rows. A server that took the request and is idle in its run loop looks different from one stuck in a wait. Not read here.
3. Kernel, DEV/DEBUG, small, not made: when the link is lost, write the current task's pid into `ip_pid` (what the 1 to 4 transition already does for a plain receive). The knote completion runs in the server's context, so the next run would print `its pid was recorded when the link closed: backboardd[58]`. It writes a debug field the stackshot code also reads, which is why it waits for a yes.

### `_checkIn`: the disassembly procedure (Mac, nothing is changed)

Addresses are cache addresses, as printed (`dsc 0x...`). Return addresses point after the call, so `_checkIn` starts at `0x18f692750` (return address minus its +264) and the call is the instruction at `0x18f692854`. The same arithmetic gives `FBSystemShellInitialize` at `0x1a70f830c` and `SBSystemAppMain` at `0x1cfa37980`.

The flags below are those of the current ipsw documentation (blacktop.github.io); the installed 3.1.756 may differ, so the first command is the check. That page's examples say `ipsw dsc` where its usage says `ipsw dyld`; if one does not exist, use the other.

```sh
DSC=/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64
A2S=~/Library/Caches/switch-ios/symbols/21H461-arm64.a2s
ipsw dyld disass --help | head -50
ipsw dyld a2s "$DSC" 0x18f692858 --cache "$A2S" -i          # symbol, image, segment
ipsw dyld disass "$DSC" --cache "$A2S" -a 0x18f692750 -c 120 > checkin.s
ipsw dyld macho "$DSC" BackBoardServices -o > bks.objc      # class, methods, protocols
ipsw dyld macho "$DSC" BackBoardServices -s > bks.strings   # C strings
grep -n -i "systemshell\|checkin\|check-in" bks.objc bks.strings
```

What to read in `checkin.s` and record:

1. Every `bl` and `blr` with its symbol: the order is the story (`objc_msgSend`, a block call, `-[BSXPCServiceConnectionProxy ...]`, a `dispatch_*` call).
2. The selector of each `objc_msgSend`: the register that holds it is loaded from a selector reference (`__objc_selrefs`); ipsw's annotation or `bks.objc` names it. The selector sent to the proxy is the protocol method that crosses the wire.
3. The connection: where `x0` of that send comes from (an ivar of `self`, a property, a global) and where that object is made. That is the init or the `+sharedInstance` of `BKSSystemShellService`; take the method names from `bks.objc` and disassemble them the same way (`-a` with their addresses from `ipsw dyld a2s` of the symbol, or `-s` with the name).
4. The service name: a string constant (an `NSString` or CFString in `__DATA_CONST`, or a C string) passed to `createImplementationOfProtocol:forClass:withName:`. `bks.strings` has it if it is a C string; for a CFString, the pointer in the disassembly is the lookup (`ipsw dyld a2s` on it).
5. The protocol: the `Protocol` passed as the first argument (`bks.objc` lists the protocol with its methods, which gives the argument list of the check-in).

Then the destination: `grep -r <service name> <cryptex>/System/Library/LaunchDaemons <cryptex>/usr/libexec` finds the job that declares it, or the binary that registers it, and `strings` on `backboardd` in the same cryptex answers whether it is backboardd.

### The server side (design, nothing run)

Once the name and the protocol are known:

1. Find the implementer: the class in `backboardd` (or the daemon the name points to) that adopts the protocol. `strings` of the binary in the cryptex, or ipsw's Mach-O listing of its Objective-C info (its flags are not checked here), gives the class and its methods; its checkIn method is the handler of this request.
2. Read the handler's path to its reply: what it does before replying (waits on a semaphore or a dispatch group, asks another service, needs the display, the HID system, an IOKit service), and whether it replies from another queue (which matches `lost yes, sent no`).
3. From that list, the initialisation conditions: which of those need things this machine does not provide yet (a service not registered, an IOKit class not matched, a framebuffer or accelerator, a sysctl, a file). Each is a candidate contract, not a cause.
4. From a saved run: whether backboardd had reached what the handler needs. backboardd first appears at about 21 s in the runs where SpringBoard starts first, and the check-in was asked at about 190 s, so if backboardd is the server, it existed for about 170 s and did not answer.

### Could `switch-no-gpu`, `IOAcceleratorES` or the display driver matter

Possible, not shown. For and against, from what is in hand:

- The check-in is early (`SBSystemAppMain`, under `dyld start`) and has no visible graphics call before it in these frames.
- A backboardd that runs the render server and the display would plausibly have to be up before it declares the system shell checked in; nothing read here says that, and the handler decides it.
- Without `switch-no-gpu` (run `ios17-erista-20261201-111327`) SpringBoard's main thread waited on backboardd's semaphore from 13.158 s for 31.3 s and then on its own thread; whether that run ever reached `_checkIn` is not known. Resolving that run's stack with the cache says which call it was in. If it was `_checkIn` too, the stub is not what holds it; if it was QuartzCore, the check-in was not reached there.
- The stub is matched and the display driver retires swaps (44176 in the 600 s run), so neither is absent. Whether either is what the handler needs is open.

Held as questions: does the handler wait for the display being ready, and does it wait for a service that does not exist here. Both are answered by the handler's code, not by a run.

## M6: the check-in's service, its server, and the data migration (Mac 2026-12-02 10:29 JST, `6042696b2`)

Static analysis and a saved-log read on the Mac. Nothing was run on the emulator for this.

### The client: what `_checkIn` asks

| item | value |
| --- | --- |
| Mach service | `com.apple.backboard.system-app-server` |
| service name, instance | `Shell`, nil |
| protocol | `BKSSystemShellServerInterface` |
| selector | `checkInAndWaitForDataMigration:completionBlock:` |
| call site | `0x18f692854` in `-[BKSSystemShellService _checkIn]`, which is the instruction before the measured return address `0x18f692858` |

So the synchronous wait of the 17:57 entry is this request. The destination is no longer a guess from the kernel side: it is the process that registers that Mach service.

### The server

The Mac mounted `composed.img` read-only and the System volume at `/tmp/switch-system`. `System/Library/LaunchDaemons/com.apple.backboardd.plist` lists `com.apple.backboard.system-app-server` under `MachServices`; its `ProgramArguments` is `/usr/libexec/backboardd` (ARM64 Mach-O, about 1.2 MB). The server class is `BKSystemShellSentinel`, which conforms to `BKSSystemShellServerInterface`. So backboardd is the destination of this request by what the system declares. That is the launchd job's claim, not a kernel observation; the kernel did not record the receiver (see the 17:57 entry).

The check-in handler starts near `0x10007130c`. Four instructions decide its route:

```
0x100071444: cbz  w25, 0x100071458
0x100071448: ldrb w8, [x19, #0x51]
0x10007144c: cbnz w8, 0x1000714e0
0x100071450: ldrb w8, [x19, #0x50]
0x100071454: cbz  w8, 0x1000714e0
```

`0x100071458` is the immediate route: at `0x1000714d8` a `blr x8` calls a wrapper block that was built for the reply. `0x1000714e0` is the pending route: at `0x100071554` it reads the object at `self+0x48` and calls a method with the block and the client as arguments. The Objective-C metadata names three ivars: `_lock_checkinCompletionsBySystemApp`, `_lock_migratorDidComplete`, `_lock_systemAppBlocked`. The mapping `+0x48`, `+0x50`, `+0x51` to those names is inferred and the offsets were not checked.

If the mapping and the reading of `w25` as "the caller wants to wait for the migration" hold, the route is: immediate when `w25` is 0; otherwise pending when the system app is blocked or the migrator has not completed; otherwise immediate. This is from five instructions and two inferences, so it is a hypothesis to test, not a result. What `w25` holds is unread.

### The migration side

`0x100022fd8` is the string `com.apple.backboardd.migration`, followed by `BSDispatchQueueCreateWithQualityOfService` and `dispatch_async`; the invoke function of the block that is queued is probably `0x1000229e4`. The function from `0x100081e50` calls `DMProgressHostIsReady` (`0x100081e78`) and `DMPerformMigrationIfNeeded` (`0x100081e8c`), and has the format `Migration complete (if performed). (Elapsed time: %.2f seconds)` (`0x100081ec8`). `BKSystemShellSentinel` also has a `dataMigratorDidComplete` method.

### What the two saved runs show

Process starts (the exec lines; duplicates are not restarts):

| process | hold 600 `...-163113` | hold 240 `...-172734` |
| --- | --- | --- |
| datamigrator | 11.890443 s (pid 98) | 11.956432 s (pid 98) |
| migrationpluginwrapper | 20.732289 s (127), 193.742011 s (283), 337.942751 s (330) | 21.646662 s (133), 192.865744 s (290) |

No `SwitchCrash` for these processes in either run. No `Migration complete` line in either, which proves nothing: that line is an `os_log` and `kernel.log` may not carry it.

Observations, without a reading attached:

- The second wrapper starts 173.0 s (600 s run) and 171.2 s (240 s run) after the first. The SpringBoard first wait was 174.1 s and 174.3 s. Both measures are in guest time, which follows instructions, so a similar length is expected for equal work and is not a link by itself.
- That second wrapper starts at 193.7 s and 192.9 s, a few seconds after the first wait ended (189.9 s, 191.1 s) and after the BoardServices wait began.
- The pid goes from 127 to 283 (and 133 to 290) in that gap: about 150 other processes were created between the two wrappers. What they were is not known.

Not concluded: that data migration causes the wait, that the migration is unfinished, or that the first and second waits have the same cause.

### What the diagnostics in the kernel can see now (source read)

| diagnostic | covers |
| --- | --- |
| `SwitchStall` (`stall.c`) | the main thread of SpringBoard and of backboardd only, selected at exec by process name; one slot each, the last exec of that name |
| `SwitchSched` (`sched/stats.c`) | SpringBoard.main, backboardd.main and backboardd's render-server, display, raw GPU and metal2vulkan threads by the names they give |
| `SwitchBusy` (`sched/busy.c`) | the same two main threads' busy stretches |
| `SwitchCrash`, `SwitchCPU` | any process, on a fatal signal or a CPU limit violation |
| the stall census | `the other cores run` is printed only for a runnable-not-run episode, and `on a core since its first line` at an episode's end lists the 4 threads of any process that gained the most CPU while it lasted |

So backboardd's other threads (the sentinel's queue, the migration queue), datamigrator and migrationpluginwrapper are not observed: no wait chain, no CPU time over time, no user stack, no IPC target. The one place they can appear is the end line of a long SpringBoard episode, as one of four. The end lines of the first waits (174.1 s and 171.4 s) were read on the Mac: neither carries a "CPU top 4 threads" part, so that route gave nothing.

### What the Mac read in the handler, the wrapper block and the migration (2026-12-03 10:41 JST, static)

- `-[BKSystemShellSentinel checkInAndWaitForDataMigration:completionBlock:]` is at `0x10007130c`. `0x100071360` calls `boolValue` on the first argument and `0x100071364` moves the result to `w25`, so `w25` is that argument's `boolValue`.
- Two routes, branch at `0x100071444` (`cbz w25` goes straight on to `0x100071458`). The `ldrb [x19,#0x51]` and `ldrb [x19,#0x50]` tests after it are read as systemAppBlocked and migratorDidComplete; the ivar offsets are not checked against the class metadata.
- Immediate route: the wrapper block is executed at `0x1000714d8` (`blr x8`). Pending route: `self+0x48` is loaded at `0x100071554`, the wrapper block is copied at `0x10007155c` and stored with `setObject:forKey:` at `0x100071570`. Both routes call `_lock_updatePrimarySystemApp` at `0x10007157c` and unlock at `0x100071584`.
- The wrapper block's invoke function is at `0x100071f1c`. It calls `BKOrientationManager` code at `0x10001c13c`, then `dispatch_async`, a client state update, an `NSDate` time record and the watchdog type handling. Its tail (`0x100072010` to `0x100072030`) loads the original completion block from `[x19,#0x30]` and, if it is not nil, calls it with a nil argument. That supports the "same thing" reading below, and does not prove it.
- Migration: the block at `0x1000229e4` passes "Data Migration" and "Bootstrap system shells" to `0x1000226ac`. The call to `[BKSystemShellSentinel sharedInstance]` and `dataMigratorDidComplete` was placed at `0x100022a48`; the Mac later read that address as a function prologue, so it is not a checked call site. The report disassembles the whole block `0x1000229e4` to `0x100022ac0` to settle it. `0x100022a7c` runs `[[BKMigrator alloc] init]` and `migrateIfNecessary`. Which global block descriptor goes with which invoke function is not checked. `-[BKMigrator migrateIfNecessary]` at `0x100081e50` calls `DMProgressHostIsReady`, `_migrateBackBoard`, `DMPerformMigrationIfNeeded`, then logs the end.
- From the saved logs: the end lines of the 174.1 s and the 171.4 s waits carry no "CPU top 4 threads" text. Near 189 s in the hold 600 run SwitchDisplay logs 42 commits in 5008 ms from datamigrator[98]; that is not a drawing success and not a completed migration. datamigrator[98] ran at 11.89 and 11.96 s; migrationpluginwrapper at 20.7 and 21.6 s, again at 193.7 and 192.9 s (and 337.9 s in the hold 600 run), 173.0 and 171.2 s apart, close to the 174 s wait. The pid jumps from 127 to 283 between those two starts. None of this is read as a cause.
- `ipsw macho disass` accepts a writable `--cache` (6 disassemblies, 12964 symbols).

### SwitchProc (implemented, DEVELOPMENT and DEBUG only; not built or run here)

`kernel/switch/diag/proc.c` (kernel side) and `proc.h` (the decisions, host tested). Targets: backboardd, datamigrator, migrationpluginwrapper, lsd, by process name.

- **Context:** one ONCE thread call, so rounds never overlap, it may sleep and fault (user stacks), and its tables need no lock. The scheduler's maintenance tick (`switch_stall_tick`, after `stall_lock` is released) only decides under `proc_lock` and enters the call. No timer, no polling.
- **When:** the first exec of a target starts the clock. A round runs when a SpringBoard main thread stall begins or ends, or as a heartbeat every 30 s of uptime; never closer than 10 s, at most 24 event rounds and 24 heartbeats, none from a minute after System Boot Complete (`switch_sched_boot_complete_ns`). An event inside the 10 s gap is kept and served when the gap ends.
- **Which processes (fair):** every name present gets one place first; the remaining places go to the process reported longest ago (lowest pid on a tie). A name with many wrappers cannot crowd out the others, and no wrapper waits more than a few rounds: 12 wrappers beside the three other names are all reported within 4 rounds with 6 places. At most 32 matching tasks are looked at, 6 reported.
- **Which threads:** at most 64 threads of a task are looked at (the line says when there are more). Idle run loops and parked workqueue threads (block hint 15) are counted, not printed. The rest go longest blocked first, then most CPU, then lowest id, up to a per-task quota that leaves room for every task of the round (headers, thread lines and second frame lines of the first 2 threads fit in 48 lines).
- **What a round prints:** `SwitchProc: round N at T s (why): K of M processes`; per task `SwitchProc: <name>[pid] cpu N ms (+D ms in S s), T threads: I idle in a run loop, P parked, U unchanged, O not shown`; per thread `SwitchProc: <name>[pid] thread 0x<id> <thread name> <state> [<s> s,] cpu N ms, pri P:` then the wait, owner chain and kernel frames of a SwitchStall line, and user frames as `dsc 0x<unslid>` or `main+0x<offset>`; a second `more user frames:` line for the first 2. Task CPU is `recount_task_times`; the `+D ms in S s` is taken against the same pid's previous round, so a long wait shows whether the peer used CPU.
- **Change only:** a thread prints again when its state, block hint, wait event or last run time changed, when it used 100 ms or more of CPU since it printed, or after 60 s. A 64-entry table keyed by thread id; the entry printed longest ago gives way.
- **Limits:** 48 lines per round, 600 per boot, then one line says output stops. Lines are capped at 900 characters like SwitchStall's; a thread's user frames that do not fit its line get a line of their own, within the process's share of the round (see the cut line design B below).
- **Locks, in order, none held across another:** `tasks_threads_lock` (walk, one `task_reference` per target); `task_lock` (copy up to 64 `thread_reference`s); one thread lock at splsched at a time for the sample and for `switch_stall_take`; no lock for `switch_stall_take_owner` (try-locks, depth 4) and for the user stack. Nothing sleeps under a lock.
- **References:** each task reference is dropped at the end of its turn (unpicked ones at once); each thread reference when the process's turn ends, or at once for a terminating thread; each snapshot is released before the next thread. A source test counts these calls.
- **Not changed:** no IPC, scheduling, migration, check-in or Boot Complete behaviour; no user-space binary. Release kernels compile it to nothing.

What it can answer: how much CPU datamigrator and each wrapper used between rounds, what backboardd's other threads wait on and for whom, and where the wrappers are in their own calls.

### SwitchProc's first run (Mac 2026-12-03 19:04 JST, `7c19cff74`, run ios17-erista-20261203-183815)

Bazel tests 5/5, XNU built, Erista hold 240 run (16:28.60 wall), no GUI, no Boot Complete. SpringBoard pid 26, backboardd pid 58, 16709 swaps, at most 59.9/s, no restart of a watched process. Rounds 1 to 10 were printed (174 grep hits, duplicates included).

- **101.4 s:** backboardd[58] thread `0x1e8` blocked 88.0 s, CPU 7 ms. Chain: backboardd `0x1e8`, `com.apple.datami[102]` `0x201`, `com.apple.datami[102]` `0x200`, `com.apple.migrat[130]` `0x2d1`, lsd[101] `0x2ae`, then a ulock with no owner. backboardd's extra frames: `dsc 0x1d21d30bc`, `main+0x81e90`, `main+0x22a9c`, `main+0x2277c`, `main+0x22a14`; `main+0x81e90` is the return address right after the call to `DMPerformMigrationIfNeeded`. The same chain at 161.6 s (backboardd `0x1e8` blocked 148.2 s, lsd `0x2ae` 130.0 s).
- **lsd CPU (process ms, thread `0x20d` ms):** 41.3 s: 2540, 170; 71.4 s: 4895, 2474; 101.4 s: 14187, 11672; 131.5 s: 28687, 26008; 161.6 s: 45898, 43124; 191.2 s: 64418, 61555; then flat: 201.3 s 64442, 211.4 s 64459, 241.5 s 64499. Large container path cache logging at the same time.
- **191.2 s:** SpringBoard left its first wait (178.7 s long this run); lsd `0x2ae` and `0x3b5` became runnable. At 191.5 s SpringBoard is in the usual check-in wait (NO_LINKAGE, sent no, lost yes).
- **241.5 s:** backboardd `0x1e8` blocked 228.1 s, CPU 7 ms, still under `main+0x81e90`. The chain now ends differently: `0x1e8`, datami `0x201`, `0x200`, `com.apple.migrat[282]` `0x8ff`, `installcoordinat[297]` `0xa3c` (runnable, pri 46). backboardd `0x1ff` has waited 229.2 s in a ulock with `main+0x30c64` in its frames; its role is not known.

What this supports and does not. The chain from backboardd's migration call down to lsd and then to installcoordination shows who each thread waited on; the end of the chain moved, so a permanent deadlock is not shown (nor excluded). The first SpringBoard wait ended when lsd's CPU use stopped growing (about 64 s of CPU in a guest interval of about 150 s, guest time follows instructions). That fits "lsd was working through a fixed amount of work" better than a timeout; it is a reading of one run and not shown. Nothing here says the migration is the cause of the missing Boot Complete.

### SwitchProc missed two of its four processes: names

`com.apple.datami[102]` and `com.apple.migrat[130]` are what the kernel has for those processes. A process that set no name of its own has `p_comm` as its name, which is its executable's file name cut to `MAXCOMLEN` (16) characters (`bsd/sys/param.h`, `p_comm[MAXCOMLEN + 1]`), and `task_best_name` returns `p_name` only when that is set. `proc.c` compared the name for equality with `datamigrator` and `migrationpluginwrapper`, so neither ever matched: every round said "2 of 2 processes". This is the cause of the missing direct reports, confirmed from the source and from the printed names; the executable file names behind the short names were not read here.

Fix (`proc.h`): an alias table, not a prefix test. A name matches an alias when they are equal, or when the name is exactly 16 characters and an alias longer than 16 starts with it. So `com.apple.datami` is datamigrator and `com.apple.migrat` is migrationpluginwrapper; `lsd2`, `com.apple.datamx`, `com.apple.datam` (15 characters) and `installcoordinat` match nothing. The aliases include `com.apple.datamigrator` and `com.apple.migrationpluginwrapper`; whether those are the real file names is an assumption that the next run checks (the process line prints the name as the kernel has it). Another binary with the same first 16 characters would be taken for it; only the name is available from a task, and the line shows it. The buffer holds 32 characters so a set `p_name` is compared whole. Fairness, references, locks and the line budget are as before.

### Cut lines (investigation)

The saved log is XNU's msgbuf read from guest memory (`tools/emu/msgbuf.py`). `os_log` writes the whole formatted text there (`_os_log_to_msgbuf_internal` has no per-line limit; the firehose record is limited to `OS_LOG_BUFFER_MAX_SIZE`, 256 bytes in KERNEL, and is not what the tool reads). That leaves three places a tail can go:

1. Our own line buffer: `STALL_LINE` is 900 characters and `switch_stall_put` dropped what did not fit, silently. A long chain plus kernel frames plus user frames is written last-first-lost, so the user frames go. This is a kernel-side limit and was invisible.
2. The msgbuf ring: the oldest part is overwritten, so a line can lose its head, never its tail.
3. The extraction: `msgbuf.py` reads the ring oldest first; a read taken while the kernel writes can end a line early.

Change (`stall.h`, `stall_snapshot.c`): a line that does not fit now ends in ` [cut]`. After the next run a line that ends in `[cut]` was cut by the kernel buffer (case 1); a line with no mark that stops at 899 characters or less than the text it should hold is cut outside the kernel's formatting (cases 2 or 3). Raising `STALL_LINE` was not done: the tail is carried by the second `more user frames:` line where there is one, and one limit for every line is easier to read than two.

### installcoordination processes (design only, not implemented)

`installcoordinat[297]` (runnable, pri 46) is the end of the chain at 241.5 s and `com.apple.migrat[282]` waits on it. The family could join the fixed list as a fifth name (`installcoordinationd`, 20 characters, so seen as `installcoordinat`; alias `installcoordinationd`, short form by the same rule). What it needs first: the fifth name raises `SWITCH_PROC_NAMES`, the fair choice gives it a place (so 4 of the 6 places go to one process of each name), and the round line budget grows only if the thread quota is rechecked (48 lines, 6 tasks, today's quota is 3). Its use is limited to its chain role: it was runnable, so what it does with its CPU is the question. Waits for approval after the next run shows the direct reports for the other two.

### Mac commands: lsd thread `0x20d` and backboardd `main+0x30c64`

```sh
LOG=out/emu/ios17-erista-20261203-183815/kernel.log
# every line SwitchProc wrote for the threads, with their frames
grep -n "SwitchProc: lsd\[101\] thread 0x20d\|SwitchProc: lsd\[101\] thread 0x2ae\|SwitchProc: backboardd\[58\] thread 0x1ff" "$LOG" | cut -c1-900
# the dsc addresses of those lines, one by one (unslid, as printed)
A2S=~/Library/Caches/switch-ios/symbols/21H461-arm64.a2s
DSC=/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64
ipsw dyld a2s "$DSC" 0x1d21d30bc --cache "$A2S" -i
# backboardd: main+0x30c64 is image offset 0x30c64, image base 0x100000000
BBD=/tmp/switch-system/usr/libexec/backboardd
ipsw macho disass "$BBD" -a 0x100030c20 -c 24
nm -n "$BBD" | awk '$1 <= "0000000100030c64"' | tail -1
```

The calls just before the return address (`0x100030c64`) name what thread `0x1ff` called; the `nm` line gives the function it is in (if the binary is stripped, only the nearest exported or local symbol). For lsd `0x20d` the question is which function the CPU time sits in; a thread that runs cannot show a stack from a block, so use the frames of the line that reports it `running` or `runnable`, if any; otherwise the next run's lines for it (the fixed matching now reports `lsd` as before).

### SwitchProc with all four processes (Mac 2026-12-03 19:53 JST, `3de2c7008`, run ios17-erista-20261203-193442)

Host tests 49/49, kernel built, hold 240 run, no restart. SpringBoard at 12.0635 s, backboardd at 21.7321 s, 18307 swaps at 59.9/s; System Boot Complete and pixels missing. Round 1 reported 3 of 3 processes, rounds 2 to 10 reported 4 of 4: the name match works.

- **datamigrator[104]:** CPU 55, 168, 192, 310, 426 ms over the rounds. Thread `0x21c` waits in Mach IPC for 80.2 s; thread `0x21d` waits in a workloop for 88.8 s.
- **migrationpluginwrapper[127]:** CPU stays at 67 ms from 25.1 s to 72 s. Thread `0x2ce` waits for a reply on a special reply port. Its frames (image offsets): `main+0x92ee8`, `main+0x93488`, `main+0x5f1c`, `main+0x5c50`. datamigrator's: `main+0x10da8`, `main+0x10a40`, `main+0x11d64` and others.
- **Cut lines:** 45 lines end in ` [cut]`, so the kernel's 900 character buffer cut them (the mark is only written there).
- **Reading:** datamigrator and the wrapper used almost no CPU while their threads waited for IPC, a workloop or a reply: both are waiting, not working, in this run. Whom they wait for is in the chain lines, not in the numbers above. Not shown: that migration is the cause, that any of these waits is a fault, that a peer is stuck.

#### CPU of the wrapper against CPU of lsd

A blocked process uses no CPU, so the wrapper's flat 67 ms says only that its thread was blocked, not on what. The earlier run's chain (backboardd, `com.apple.datami`, `com.apple.migrat`, lsd `0x2ae`, ulock) and lsd's CPU (64.4 s by 191.2 s, then flat) would make the picture "wrapper blocked behind lsd while lsd works". That is a reading of the earlier run. For this run it holds only if three things line up, and the data given here does not say yet:

1. The wrapper thread `0x2ce` line names lsd (or a thread that waits on lsd) as its owner or chain end, not another process.
2. lsd's CPU grew in the same rounds in which the wrapper's stayed flat.
3. The wrapper's CPU moves, and the chain changes, in the rounds after lsd's CPU stops growing.

`python3 -m tools.emu.proc_rounds kernel.log` (new, host only) prints each process's CPU per round with the increment and the cut lines with what each still holds, so 2 and 3 are one table. If 1 shows another owner, the reading is wrong for this run.

#### Symbols: migrationpluginwrapper and datamigrator

Offsets are from the image base `0x100000000` of the main executable (as for `backboardd` `main+0x81e90`, which fell right after the `DMPerformMigrationIfNeeded` call). Each is a return address: the call is the instruction before it.

```sh
SYS=/tmp/switch-system
WRAP=$(find "$SYS" -name migrationpluginwrapper -type f | head -1)   # or the file whose name starts com.apple.migrat
DM=$(find "$SYS" -name datamigrator -type f -o -name com.apple.datamigrator -type f | head -1)
echo "$WRAP" "$DM"
at() { # binary, image offset: the 12 instructions before it, and the symbol around it
  addr=$(printf '0x%x' $((0x100000000 + $2)))
  xcrun llvm-objdump -d --no-show-raw-insn --start-address=$((addr - 0x30)) --stop-address=$((addr + 4)) "$1"
  nm -n "$1" | awk -v a="$(printf '%016x' $addr)" '$1 <= a' | tail -1
}
for off in 0x92ee8 0x93488 0x5f1c 0x5c50; do echo "== wrapper main+$off"; at "$WRAP" $off; done
for off in 0x10da8 0x10a40 0x11d64; do echo "== datamigrator main+$off"; at "$DM" $off; done
```

Reading it: the `bl` or `blr` before the return address names the callee (a `bl 0x...` target is a symbol in `nm`, a stub for an imported one: `xcrun llvm-objdump --macho --bind` or `ipsw macho info -b` lists the import by stub). Stripped binaries give only the nearest local symbol; then use the Objective-C method names (`xcrun llvm-objdump --macho --objc-meta-data`) and strings near the function.

Who calls a function `F` (callers up the stack, one level at a time): find `F`'s start address from `nm`, then

```sh
xcrun llvm-objdump -d --no-show-raw-insn "$DM" | grep -n "bl[[:space:]]*0x<F start, hex>" 
```

Each hit is a call site; its return address minus the image base should be one of the offsets already in the stack (`main+0x11d64` after `main+0x10a40`, and so on). Frames in the log are already callers of each other, so the order of the offsets is the answer for the chain; the disassembly names the callee at each. For the dsc frames of those lines use `ipsw dyld a2s "$DSC" <addr> --cache "$A2S" -i` as before.

### Cut lines: a design that keeps the log budget

What gets cut: the buffer is filled in the order identity and state, wait, owner, chain hops, kernel frames of each hop, then user frames; the last in the order is lost first. `chain ends:` is written after the hops, so a line that has no `chain ends:` lost part of the chain too. Whether the 45 lines lost only their user frames, or chain as well, decides how far the change must go; the table from `proc_rounds` says (`chain ended`, `user frames`, `hops` per cut line).

Options, with their cost in lines:

- **A, user frames always on their own line.** The wait and chain line keeps the 900 characters; the frames get their own 900. One extra line for every printed thread; the quota drops from 3 or 4 per task to 2 (48 lines, 6 tasks), so fewer threads per round. Simple and never cut by frames.
- **B, a continuation line only when a line would be cut (recommended).** Build the user frames text first, in its own buffer (the second `more user frames:` line already does this). Append it to the main line when it fits whole; otherwise write it as its own line. Cost: one line only for threads that today are cut (45 of the log's lines), not for the rest. To keep the choice of threads fair, the extra line comes out of the task's own allowance and is dropped, with one count in the task line (`N frame lines not written`), when the allowance is spent; a thread line is never dropped for it.
- **C, a shorter chain hop.** Hops repeat the wait kind, the pri and 6 kernel frames; keeping the kernel frames for the first hop and the last only would give back about 100 characters a hop. This helps a chain that is cut itself and does not need more lines; it changes what existing lines carry, so `proc_rounds` and the symbol notes above would read both forms.
- **D, a larger line.** The msgbuf has no per-line limit, but the ring is finite and a longer line takes more of it; rejected while the ring has been seen filling.

Nothing is implemented. Which of B or C: after the `proc_rounds` table of the 45 lines (if most have `chain ended` yes and `user frames` no, B alone is enough; if the chain is cut, C first). `tools/emu/gui.py`'s stall line match is on `main thread 0x`, which neither adds.

### The wrapper's wait on lsd (Mac 2026-12-03 20:00 JST, run ios17-erista-20261203-193442)

migrationpluginwrapper[127] thread `0x2ce`: CPU 22 ms throughout, blocked 3.0 s, 79.9 s, 140.0 s, the same IPC port in every line. Early lines: the port's receive right is in transit, queued at a port that lsd[103] receives. Later lines: a turnstile wait on lsd[103] thread `0x338`, which is blocked in a ulock at priority 47; `chain ends: the wait names no owner thread`; lsd's kernel continuation `0xfffffff00791c41c`. So the wrapper to lsd wait seen in the earlier run (lsd[101] `0x2ae`) is seen again, this time with lsd[103] `0x338`; the pids and thread ids differ between runs.

Not shown: a deadlock, a fault in the ulock code, a migration fault, or that `0x338` is stuck rather than slow: the ulock wait has no recorded owner, so what would wake it is not in the log.

#### Why a ulock wait can end a chain with no owner (xnu-10063 `bsd/kern/sys_ulock.c`; xnu-12377 has the same code)

- The turnstile's inheritor is set from `owner_thread` (`turnstile_update_inheritor` in `sys_ulock_wait2`). `owner_thread` is non-null only for opcode `UL_UNFAIR_LOCK` (2), the one that sets `set_owner`: the owner is the thread whose port name is in the lock word, looked up in the waiter's own task (`ulock_resolve_owner`, `PORT_INTRANS_THREAD_IN_CURRENT_TASK`).
- `UL_COMPARE_AND_WAIT`, `UL_COMPARE_AND_WAIT_SHARED`, `UL_COMPARE_AND_WAIT64` and its shared form (1, 3, 5, 6) never set an owner (`kdp_ulock_find_owner` reports owner 0 for them). A thread blocked there has no owner in any kernel view; who wakes it is known only from the user code that calls `__ulock_wake`.
- A `UL_UNFAIR_LOCK` wait also shows no owner when the lock word names a thread that has died (`MACH_PORT_DEAD`: the wait goes on with no owner, "to avoid blowing up the no-tsd pthread lock"). A word that is not a thread port of this task (0, or another task's) does not wait at all (`EOWNERDEAD`, the call returns).
- `UL_UNFAIR_LOCK64_SHARED` (4) is listed in `kdp_ulock_find_owner` but `sys_ulock_wait2` does not accept it (`EINVAL`).
- The log records "ulock" (block hint) and the waitq's turnstile, not the opcode or the lock address, so from the log alone `0x338` is either a compare-and-wait wait (no owner by design) or an unfair lock with a dead owner. The first is the likelier shape for a wait that lasts 140 s with a living process, but nothing here shows it. The user frames decide (below).

#### Symbols for lsd `0x338`, and what could finish its wait

All from the saved log; no new emulator run.

```sh
RUN=out/emu/ios17-erista-20261203-193442; LOG=$RUN/kernel.log
python3 -m tools.emu.proc_rounds "$LOG" 0x338      # its lines by round: state, seconds blocked, chain end, frames
python3 -m tools.emu.proc_rounds "$LOG" 0x2ce      # the wrapper's
python3 -m tools.emu.proc_rounds "$LOG"            # CPU of every process by round, cut lines
SYS=/tmp/switch-system; LSD=$(find "$SYS" -name lsd -type f | head -1)
A2S=~/Library/Caches/switch-ios/symbols/21H461-arm64.a2s
DSC=/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64
python3 -m tools.emu.proc_rounds "$LOG" 0x338 | grep -o 'dsc 0x[0-9a-f]*' | sort -u | while read -r _ a; do
  echo "== $a"; ipsw dyld a2s "$DSC" "$a" --cache "$A2S" -i; done
python3 -m tools.emu.proc_rounds "$LOG" 0x338 | grep -o 'main+0x[0-9a-f]*' | sort -u | while read -r m; do
  off=${m#main+}; at "$LSD" "$off"; done            # `at` is the function from the symbol notes above
```

Reading it: the lowest `dsc` frame is the wrapper around `__ulock_wait` (`_os_unfair_lock_lock_slow`, `_dispatch_thread_event_wait_slow`, `_pthread_...`); that name settles the opcode: os_unfair_lock and the dispatch gate use the unfair lock, the dispatch thread event and the pthread condition variable use compare-and-wait. The first `main+` frame above the dsc frames is the lsd function that waits; its disassembly and the strings near it (log text, selector names) say what it waits for. Who can finish it: the other lsd thread that calls the matching signal (`_dispatch_thread_event_signal`, `os_unfair_lock_unlock`). The candidate in the log is the thread whose CPU grew while this one waited: the thread lines of lsd with `running` or `runnable` and a large `cpu` (in the earlier run thread `0x20d`, 61.5 s of 64.4 s); its frames name the work (`proc_rounds` on its id), and the code that signals `0x338`'s event is in the function that those frames sit under. That link is a reading from the call graph, not shown by the log.

#### Same stack as the earlier run

`python3 -m tools.emu.proc_rounds out/emu/ios17-erista-20261203-183815/kernel.log 0x2ae` and the same for `0x338` in this run; compare the `dsc` lists (cache addresses are the same for the same cache, so equal addresses are equal frames) and the `main+` lists (the same lsd binary). The same lowest frames and the same `main+` return addresses mean the same wait site; different ones mean two sites that both end in a ulock with no owner.

#### Does the wrapper's wait end when lsd's CPU stops growing

From the same three outputs: lsd's CPU delta per round, the wrapper `0x2ce` seconds blocked and chain end per round, and datamigrator's. The check is the round in which lsd's `+D ms` falls to near 0, and whether `0x2ce`'s state, its chain end or its seconds blocked (a reset) change in that round or the next one. A run in which the wrapper is still blocked after lsd's CPU has stopped is evidence against "waiting for lsd's work" for that run; one in which it unblocks fits it and does not prove it. The run has 10 rounds over 240 s, so the resolution is one round (30 s).

#### A kernel diagnostic for the ulock opcode (design only; not implemented)

The opcode and the lock address are the two facts the log lacks. `thread->wait_event` of a ulock waiter is its `ull_t` and stays valid while the thread waits (the waiter holds a reference); `ull->ull_opcode`, `ull->ull_key.ulk_addr` and `thread_tid(ull->ull_owner)` could be read under the waiter's thread lock, and printed as `ulock opcode N addr 0x...` by `switch_stall_put_blocked`. `ull_t` is private to `sys_ulock.c`, so it needs one DEBUG accessor there (like `kdp_ulock_find_owner`), and one per tree: the structs match today, which a test would pin. It is held back until the symbol analysis says whether it is needed: if the lowest frame already names the library function, the opcode is known without a run.

### lsd's CPU, the ulock wait and the wrapper's pid (Mac 2026-12-03 20:04 JST, run ios17-erista-20261203-193442)

- **lsd[103] process CPU:** 45578, 63647, 64613, 64653 ms; the increments over the last rounds 18068, 966, 40 ms.
- **lsd thread `0x338`:** blocked 16.4, 76.5, 136.6 s, thread CPU 0 ms; the ulock's turnstile and event are the same in every line. User PC `0x1cb786bdc`, LR `0x18f558a80`; first eight frames `0x18f558e40`, `0x187d7cb08`, `0x187d7ca24`, `0x186ed0490`, `0x186ecf460`, `0x186ece7e4`, `0x186ece6c0`, `0x1dd674ee8`. 19 frames are the same as those of `0x2ae` in the earlier run: the same wait site in two runs.
- **migrationpluginwrapper:** PID 127 stays at 67 ms, thread `0x2ce` at 22 ms, waiting up to 140 s. Later a PID 296 is seen, CPU 566 then 1948 ms.
- **datamigrator thread `0x21c`:** blocked time 140.3 s, then 4.1 s; CPU 105 then 107 ms; same IPC port and stack.

Reading, from these numbers only: lsd's CPU stopped growing between the later rounds; the datamigrator thread then had a new, short wait at the same port and stack, with 2 ms of CPU between: it was woken, ran, and waited again at the same place (blocked time counts from the last time the thread ran). A wrapper with a new pid appears. These happen in the same stretch of rounds; that they are one chain of cause is not shown, the order within a 30 s round is not known, and nothing here says the migration is faulty, a deadlock exists or the ulock code is wrong.

### proc_rounds and the real log format

The first `proc_rounds` assumed one record per line and printed "0 cut lines" on the real log. `os_log` writes into the msgbuf with no newline (`_os_log_with_args_internal(..., addcr FALSE)`; only `printf` lines such as `SwitchCrash` end in one), so records run together, the msgbuf can be read twice, and another message can follow a cut line directly. `proc_rounds.py` now takes a record from `SwitchProc: ` to a newline, a timestamp, the next record, another `SwitchStall`, `SwitchCrash`, `SwitchCPU`, `SwitchSched`, `SwitchBusy` or `SwitchDisplay` message, or the ` [cut]` mark; a record seen twice in one round counts once. 15 host tests over a fixture with those shapes; mutants of each rule killed. A different message that directly follows an uncut record stays at its end, which changes no field unless it begins with a hex digit right after a frame. The real log was not available here: the fixture shapes follow the kernel source and the Mac's description, so run it once on `kernel.log` before trusting the counts.

```sh
LOG=out/emu/ios17-erista-20261203-193442/kernel.log
python3 -m tools.emu.proc_rounds "$LOG"                    # processes with their first and last round, CPU by round, who came and went, cut lines
python3 -m tools.emu.proc_rounds "$LOG" --rounds 8:10      # every SwitchProc record of rounds 8 to 10 (192.1 to 222.2 s)
python3 -m tools.emu.proc_rounds "$LOG" 0x338              # one thread by round (also its "more user frames" lines)
```

If the output still says `0 cut lines` while `grep -a -c '\[cut\]' "$LOG"` is 45, send 600 characters around one `[cut]` (`grep -a -o '.\{300\}\[cut\].\{300\}' "$LOG" | head -1`): the boundary is then something this version does not know.

### Rounds 8 to 10, in order

1. `--rounds 8:10`: for each round its time and why (heartbeat or a SpringBoard stall event), the four process lines with their CPU increments, and the thread lines that changed.
2. In the `rounds:` table the line of each round ends in `<new ...; gone ...>` where a pid appears or disappears: that gives the round in which 127 was last reported and 296 first.
3. The lsd increments (18068, 966, 40 ms) put the end of its work between two rounds; `0x338`'s next line after that (state, seconds blocked) and the wrapper `0x2ce` line show what changed in the round after.
4. SpringBoard's side: the end of its check-in wait is a `SwitchStall` line, not a SwitchProc one: `grep -a -o 'SwitchStall: SpringBoard\[[0-9]*\] main thread[^S]\{0,160\}' "$LOG"` and read the times in those lines (the log has no timestamps of its own).

### Wrapper pid 127 to 296: what it was

The kernel log keeps only what the diagnostics write. A crash is logged (`SwitchCrash`, with the exit reason), a normal exit or a kill that is not a core-dump signal is not, and the arguments (which plugin) are not recorded at all.

```sh
python3 -m tools.emu.proc_rounds "$LOG" | grep -a "migrat"                       # lifetimes of both pids
grep -a -o 'SwitchCrash: [^S]*\[\(127\|296\)\][^S]*' "$LOG"                   # a crash of either
grep -a -o 'SwitchCPU[^S]*\[\(127\|296\)\][^S]*' "$LOG"                       # a CPU limit event
python3 -m tools.emu.proc_rounds "$LOG" 0x2ce | tail -6                       # its last lines before it was gone
python3 -m tools.emu.proc_rounds "$LOG" | grep -a "round\|<" | head -30       # the round of the change
```

What each outcome means: a `SwitchCrash` line for 127 is a crash with its reason; none, with `gone` in a later round, is an exit or a kill that does not dump core (the log cannot say which); a 296 with the same name and a few seconds of difference is another instance of the same binary, and which plugin it serves is not in the log. The exit status, the parent and the first argument would settle it: a DEV/DEBUG line for the four families in `switch_diag_proc_exit` (the status `rv`, `p_exit_reason`, the parent's pid and name) and in the exec hook (the first argument). Not implemented; it changes kernel code, which was held back this time.

### lsd's 19 frames

The eight addresses above are cache addresses; the rest are in the `more user frames` line. Symbols (the Mac has the cache and the a2s file; this environment has neither):

```sh
A2S=~/Library/Caches/switch-ios/symbols/21H461-arm64.a2s
DSC=/tmp/switch-cryptex/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64
{ python3 -m tools.emu.proc_rounds "$LOG" 0x338 | grep -o 'dsc 0x[0-9a-f]*'; echo "dsc 0x1cb786bdc"; echo "dsc 0x18f558a80"; } |
  awk '!seen[$0]++' | while read -r _ a; do echo "== $a"; ipsw dyld a2s "$DSC" "$a" --cache "$A2S" -i; done
```

Read from the bottom: the first frame above the syscall stub is the library function that called `__ulock_wait` (its name tells the opcode, see the ulock note above); the frames above it are lsd's own work through libraries up to a `main+` frame, if any. LR `0x18f558a80` is the return address of the call out of the leaf; PC `0x1cb786bdc` is inside the syscall wrapper. The frame list and its functions are what to send back: they name the wait and the code that has to signal it, and with the next lsd line that is running or runnable the thread that does the work.

### The real log through proc_rounds (Mac 2026-12-03 20:23 JST, `44855d92e`)

The fixed `proc_rounds` read all 10 rounds. After removing duplicates there are 23 cut records: all 23 have the chain ended (`chain ends:` written), 20 reached user frames and 3 did not; every one is 911 characters (899 of the buffer plus the 12 character `SwitchProc: ` prefix, so the buffer's own limit). lsd[103] ended at 64653 ms with increments in rounds 6 to 10 of 15256, 16466, 18068, 966 and 40 ms. migrationpluginwrapper[127] was reported in rounds 2 to 8 at 67 ms, [296] in rounds 9 and 10 (last 1948 ms): between 192.1 s and 202.2 s the old pid is no longer reported and the new one appears. datamigrator[104] ended at 865 ms.

Reading: lsd's work was done by about round 8 (the increments fall from 18068 to 966 and 40 ms) and the wrapper's pid changed in the same window. That the two are connected is not shown; the log has the order of rounds and no finer order. What SpringBoard's check-in wait did in that window is in the `SwitchStall` lines; that is the first thing to read (below).

#### Cut lines: design B implemented (`diag/proc.c`, `proc.h`)

All 23 chains ended, so the loss was user frames only; design B was taken, C and a bigger buffer were not.

- The thread's wait and chain line is written as before. Its user frames are built in a buffer of their own and go on the line when the whole text fits (`switch_proc_place_frames`: main text plus frames under the 900 character buffer), else on a line of their own: `<name>[pid] thread 0x<id> user pc ... lr ..., frames ...`. A thread whose frames were not read (no user registers) gets neither: the line is as before, as for backboardd `0x200`.
- The second `more user frames:` line of the first two threads is such a line too. Both kinds wait in a table until the thread lines of their process are written and are then written while the process's share lasts, in thread order; a thread line is never given up for them.
- A process's share of a round is (48 less the round line) divided by the processes of the round (7 for 6 processes). The quota now keeps a header, the thread lines, the two second lines and one note (3 thread lines for 6 processes, 6 for 4). If extra lines are left out, the last line of the process's share is `<name>[pid] N frame lines not written (the process's share of the round is spent)`.
- Unchanged: `STALL_LINE` (900), the 48 lines of a round, the 600 lines of a boot, the fair choice of processes and threads, locks and references (the snapshot is released before the next thread; nothing new is held).
- `gui.py`: the SwitchStall match (`SwitchStall: SpringBoard[pid] main thread 0x`) does not match any SwitchProc line; a test with the new lines, a chain naming SpringBoard and the note shows no change.
- `proc_rounds`: the new lines are records of their own; a thread's frame list joins the line and its frames line; the cut table says whether a cut line's frames have their own line; the omitted count is printed by process. Tests: pure decisions (share, extras written, placement at the buffer's edge, the 911 character case, no frames at all), the worst case stays inside the share for 1 to 6 processes, source order (thread lines before the flush), and `proc_rounds` over a fixture with the new lines, the `0x200` shape and a note line.

#### One command for the wait

```sh
tools/emu/proc_wait_report.sh out/emu/ios17-erista-20261203-193442 0x338 lsd
```

It writes `proc-wait-report.txt` in the run and prints: the process table (first and last round, CPU by round, `new` and `gone` pids, cut lines); rounds 8 to 10 in full; thread `0x338` by round; its dsc frames resolved with `ipsw dyld a2s` and its `main+` frames with `nm` against the lsd binary under `/tmp/switch-system`; every `SwitchCrash` and `SwitchCPU` line (a wrapper crash would be there; a clean exit or a kill is not logged); and SpringBoard's main thread `SwitchStall` lines, whose own times give the end and the next wait of the check-in. Variables `A2S`, `DSC` and `SYS` override the paths. The frames of the thread include its user PC and LR. It only reads files.

What to read in it, in order: (1) the lsd frames: the function that calls `__ulock_wait` and the lsd function above it, which name the wait; (2) rounds 8 to 10 against SpringBoard's lines: what SpringBoard's check-in wait did after lsd's increments fell to 966 and 40 ms (ended, ended and began another, or stayed); (3) `gone` and `new` for the wrapper against a `SwitchCrash` line for 127: none means an exit or a kill the log does not keep. Nothing in the report changes any behaviour, and its results do not show that the migration, lsd's ulock or a deadlock is the cause of the missing Boot Complete.

### What lsd's thread waits for (Mac 2026-12-03 20:41 JST, `proc_wait_report.sh`, run ios17-erista-20261203-193442)

The frames of lsd thread `0x338` resolved, from the top: `___ulock_wait`, `__dlock_wait`, `__dispatch_group_wait_slow`, `_LAUNCH_SERVICES_CLIENTS_ARE_WAITING_FOR_THE_DATABASE_TO_FINISH_SEEDING`, `-[LSDatabaseBlockingFetchClient getServerStoreBlockingWithCompletionHandler:]`, then NSXPCConnection. So the ulock with no owner is a `dispatch_group_wait` (libdispatch's compare-and-wait style lock, which is why the kernel names no owner, as the XNU reading above predicted), and the function names itself: lsd serves an XPC request that needs the Launch Services database and waits for the database's first build ("seeding") to finish. The name `_LAUNCH_SERVICES_CLIENTS_ARE_WAITING_...` is Apple's own marker for that wait.

- **The thread doing the work:** at 202.2 s lsd's process CPU was 64613 ms and thread `0x224` had used 61730 ms of it (95.5%). The CPU table (increments 15256, 16466, 18068, 966, 40 ms) puts the end of that work between rounds 8 and 9. Whether `0x224` is the seeding is a reading: its stack was not yet looked at (below).
- **SpringBoard:** the first long IPC wait began at 16.6 s and lasted 177.8 s; it ran again at about 194.4 s; the next wait began at 194.7 s, with `sync link 4 NO_LINKAGE`. Its whole record, reply port and frames are in the report's last part (not yet read).
- **The migration's wait, by round:**

| time | datamigrator waits for |
| --- | --- |
| 192.1 s | wrapper pid 127, which waits for lsd `0x338` (the seeding wait above) |
| 202.2 s | wrapper pid 296 thread `0x945`, in a semaphore wait |
| 222.2 s | wrapper pid 296 thread `0x945`, which waits for installcoordinat pid 302 thread `0xa8a`, runnable |

At 222.2 s the wrapper's wait is 0.0 s old and installcoordinat is on a run queue, so the chain moved on to new work; this is not an abnormal state. Taken together the waits seen so far are: SpringBoard's first wait on lsd while lsd seeded the Launch Services database, then (after the database work) the migration's calls into the wrapper and installcoordination, and SpringBoard's second wait. That order is an observation of when things happened. It does not show that any of these waits is the reason Boot Complete is missing, that the migration is faulty or stuck, or that the ulock or IPC code is at fault.

#### The report, extended

`proc_wait_report.sh` printed SpringBoard's lines cut and the crash lines cut because it used `grep -o 'SwitchStall: ...[^S]*'`, which stops at the first capital S. `proc_rounds --records PREFIX [--match TEXT] [--since SECONDS]` now writes every such record whole (the same record rules as the SwitchProc ones: a record ends at a newline, a timestamp, another Switch message or its ` [cut]` mark; a repeated record counts once), and the script uses it for SpringBoard (from an uptime, default 190 s, with the lines that follow a record), `SwitchCrash` (all, then those that name `[127]`), `SwitchCPU` and every SwitchProc record that names `installcoordinat`. Two threads by default (`0x338`, `0x224`), each by round with its frames resolved; the dsc frames of the SpringBoard records are resolved too. 25 host tests, mutants killed.

```sh
tools/emu/proc_wait_report.sh out/emu/ios17-erista-20261203-193442 0x338,0x224 lsd 190
```

(the third argument is the binary the `main+` frames belong to; the SpringBoard dsc frames need no binary). The crash question for pid 127 is answered by its `[127]` section: a record there is a crash with its reason, the count `0 records` means no crash line exists in the whole log (a clean exit, or a kill that does not dump core, are not logged). The log is searched whole; an earlier line cut at 40 entries was the script's `head`.

How to read `0x224`: a thread that is running on a core has no saved user registers to read, so a `running` line may carry no frames; a `runnable` line (off its core) has them. If no line of `0x224` has frames, the stack of the seeding work is not in this log, and `proc_rounds LOG 0x224` says so (`frames` empty); the next run can catch it only by luck, because SwitchProc looks once a round.

### Next run: tests, build and hold 600

Nothing below was run here.

1. Host tests, cache off: `bazel test //kernel/tests:xnu_proc_test //kernel/tests:xnu_stall_test //tools/emu:proc_rounds_test //tools/emu:gui_test --cache_test_results=no`. Expect `xnu_proc_test` 39, `xnu_stall_test` 24 (the `data` fix is in), `proc_rounds_test` 44.
2. Kernel and run in one command (the check builds what changed): `bazel run //tools/emu:check -- --kind=ios17 --board=erista --until gui --hold 600 --timeout 7200 --bootargs "switch-no-gpu"`. About 2.6 wall seconds per guest second: 27 minutes in the earlier 600 s run.
3. `tools/emu/proc_wait_report.sh out/emu/<new run> 0x338,0x224 lsd 190`, the thread ids to be taken from the new run's round lines (they change from run to run; the report's `rounds:` table and the SwitchProc thread lines name them).
4. What the 600 s hold can show that 240 s could not: whether the migration's chain keeps moving after 222 s or stops at a wait; whether SpringBoard's second wait ends, and with what; whether System Boot Complete comes; whether pids keep changing (`new` and `gone` in the table). SwitchProc stops a minute after Boot Complete. Its heartbeat limit is now 24 (about 720 s), and the line budget keeps 240 of the 600 lines for rounds after the twelfth, so a busy early phase cannot use up the late rounds (see the next section).

### Check-in analysis and hold 600 preparation (Mac 2026-12-03 20:55 JST results; code here, unbuilt)

Nothing below was built or run here. Only host tests ran.

Measured (run ios17-erista-20261203-193442, hold 240): see NOTES. In short: SpringBoard's `-[BKSSystemShellService _checkIn]` sat in a synchronous XPC send for 177.8 s, ran at about 194.4 s and waited again from 194.7 s. backboardd `0x1e8` stayed in the migration call until the end. lsd `0x338` waits for the Launch Services database to finish seeding, while lsd `0x224` spent 95.5% of its CPU in `createAndSeedLocalDatabase`. 101 `SwitchCrash` records, none for pid 127. 0 `SwitchCPU` records.

**What the check-in targets (static, earlier).** Service `com.apple.backboard.system-app-server`, protocol `BKSSystemShellServerInterface`, selector `checkInAndWaitForDataMigration:completionBlock:`, served by backboardd's `BKSystemShellSentinel`. The handler either answers at once or stores the wrapper block in a dictionary at `self+0x48`. `dataMigratorDidComplete` (called from `0x100022a48`) is the other end of that store. The ivar offsets and the claim that the sync reply is the held block are unverified.

**Relation to backboardd's migration wait (hypotheses, none shown).**
- H1: the first SpringBoard wait is answered by `dataMigratorDidComplete` after `DMPerformMigrationIfNeeded` returns. Then SpringBoard's wait ends only when backboardd's `0x1e8` leaves `main+0x81e90`. Against: SpringBoard ran at 194.4 s while `0x1e8` was still in that call at 202.2 s and 222.2 s.
- H2: the first wait ends for another reason (the handler's immediate route, or a timeout), and the second wait is the one gated on migration. Against: nothing yet. For: the second wait starts 0.3 s after the first ends.
- H3: the two waits are different requests in the same sentinel, and the migration gate is not what holds either. For: the stack shows only `_checkIn`.
Decision conditions for the hold 600 run (`--follow main+0x81e90`):
- SpringBoard's second wait ends within one round of `0x1e8` leaving `main+0x81e90`: supports H1 for that wait.
- The second wait ends while `0x1e8` is still in that call: the wait is not gated on the migration return. H1 is dropped for that wait.
- `0x1e8` leaves the call and the second wait does not end: something after the migration holds the reply.
- Neither moves until the end: look at lsd `0x224` (does seeding end, `createAndSeedLocalDatabase` gone from its frames) before anything else.

**NO_LINKAGE and link lost (xnu-10063, read here).** `ip_sync_link_state` NO_LINKAGE is reached by a plain receive copyout, a dropped workloop knote, a thread unbind or a released send-once right. `ip_pid` is only written on the PORT to NO_LINKAGE move, so "no receiver pid" is normal after a receive. `ip_srp_lost_link` is set only by `filt_machport_turnstile_complete_port` while `ip_srp_msg_sent` is 0. `ip_srp_msg_sent` is set when any message is queued, a send-once notification included, so a client still blocked with "sent no" means the send-once right is alive somewhere. "NO_LINKAGE, lost yes, sent no" is therefore the ordinary shape of a request a workloop server took, finished the event for, and has not answered. It is normal as a state. It would be abnormal only if the right were gone and no message sent, which would have woken the client.

**Why the responder is not named.** The kernel line shows the client's port and link state, not which task holds the send-once right. A named holder needs a scan of the IPC spaces for a send-once right to that port. That scan is version specific (space and entry layouts differ between xnu-10063 and xnu-12377), has to try-lock, and was not built. The cheaper route is static: read `dataMigratorDidComplete` and the pending-route store in the backboardd binary (the report script now prints its first instructions when `xcrun llvm-objdump` is present).

**Code changes (host tested only).**
- `installcoordinationd` is a fifth family (alias index 4). `installd` is not added: no run has shown it.
- Heartbeats 24. The line budget reserves `SWITCH_PROC_LINES_LATE` (240) of the 600 lines for rounds after `SWITCH_PROC_EARLY_ROUNDS` (12), so early rounds stop at 360 and late rounds keep their lines. A round that cannot print says so once.
- `proc_rounds`: addresses cut by `[cut]` are not counted as frames; `user pc` lines (design B) and old `more user frames` lines are told apart; `--addresses` prints whole addresses once each; `--follow main+0x81e90` lists, by round, which threads hold a frame, next to SpringBoard's wait starts and ends; `--threads NAME` picks a process's longest waiters and busiest threads.
- `tools/emu/hold600.sh` runs the whole next step; `proc_wait_report.sh` takes `auto` thread ids and a frame to follow.

**Design B check on the next kernel.** Old `more user frames` lines are not evidence. Look for `thread 0x… user pc` lines, no ` [cut]` on a thread line that has a chain, and `frame lines not written` only where a process's share ran out. Frames duplicated by the concatenated log and addresses cut at the line's end are not frames.

### Hold 600 results (Mac 2026-12-03 22:50 JST, new kernel with design B and the late line reserve)

Recorded from the Mac report. The saved run is not in this sandbox, so none of the analysis asked for on pid 327 (stacks, symbols, plugin, last wait) was done here.

- **SwitchProc:** 21 rounds from 15.3 to 583.0 s. 8 cut records, chain ended 8 of 8. Design B's own `user pc` lines were seen. `datamigrator` had 19 `frame lines not written`. installcoordinationd was observed directly (pid 293, last CPU 22721 ms, increments about 0 ms after 402.8 s).
- **Migration wrapper by pid:** 120 in rounds 2 to 7 (CPU 70 ms), 287 in rounds 8 to 13 (5889 ms), 327 in rounds 14 to 21 (73398 ms). CPU increments late in the run: 18171, 19504, 19106, 15321, 75, 0, 0 ms. Whether the pid changes are exits, crashes or restarts is not established.
- **SpringBoard:** back from the first long wait at 198.5 s, `-[BKSSystemShellService _checkIn]` wait from 198.7 s (NO_LINKAGE, sent no, lost yes), no `ran again` after that.
- **backboardd:** pid 58 thread `0x20a` blocked 569.5 s at 583 s, still holding `main+0x81e90`.
- **New crash record:** iconservicesagent[114], signal 11, PC 0x0, FAR 0x0, LR `dsc 0x1976faac4`.

Not concluded: that the CPU stop of pid 327 or the iconservicesagent crash is the cause of the block. Both are observations next to it. A jump to PC 0 is a call through a null function pointer or block; whether it relates to the migration is open.

Open questions and what answers them, all from the saved run with `tools/emu/hold600.sh`'s report (no new run):
- Pid 327: its threads, waits and chain in rounds 14 to 21, and the frames while it used CPU (372 to 492 s) against after it stopped (523 to 583 s). The report prints every record of the wrapper pids found in the log, with frames resolved against `migrationpluginwrapper`.
- Which plugin it runs and what it waits on last: only a frame or a chain that names it can say; a wrapper record without either leaves it open.
- Crash records for each wrapper pid (the earlier fixed `[127]` search is gone; every wrapper pid is searched).
- The static `dataMigratorDidComplete` lookup now prints why it fails: whether the backboardd binary is under `SYS`, whether `xcrun` and `llvm-objdump` exist, how many metadata lines and name matches there are, and a disassembly around the earlier call site `0x100022a48` when the metadata has no entry.
- `ROUNDS` (default `last:8`, or `14:21`) picks the rounds; `--pids NAME` lists a name's pids; `--rounds` takes `--match` and `--addresses`.

### Wrapper pid 327 waits in Core Location (Mac 2026-12-03 23:05 JST report; static work here, unbuilt)

**Measured (from the Mac report, not re-read here).**
- GUI: display-active, 48489 swaps, best 59.9 per second; SpringBoard started; Boot Complete missing; pixels missing; last screen the boot logo. A plain text match for "System Boot Complete" is not a success test.
- Wrapper 327 thread `0xc6c`, frames from the user side: `main+0x3bfe0c`, `_CLInternalPerformMigration+224`, `func_1943c5f14+120`, NSXPCConnection, `_xpc_connection_send_message_with_reply_sync`. Special reply port `0xd45b0b823cdab34d`, NO_LINKAGE, sent no, lost yes. Blocked 18.4 s at 372.6 s, 78.5 s at 432.8 s, 138.6 s at 492.8 s, 198.7 s at 553.0 s, CPU 8 ms each time. At 583 s the chain is backboardd `0x20a`, datamigrator `0x22d`, datamigrator `0x22c`, wrapper 327 `0xc6c`, a synchronous Core Location reply.
- Other wrapper threads ran image work: `ATXWritePlugin::writeASTCData`, `IIOWritePlugin::createLZFSECompressedData`, `lzfseEncodeMatches`, ISIcon, XBLaunchImageProvider, `ColorSyncProfileGetMD5`. That is the 73 s of CPU and it is not the wait of `0xc6c`.
- iconservicesagent[114] crashed in CoreUI vector glyph rasterization. At 372.6 s wrapper `0xc5f` waited on iconservicesagent[341] `0xe0d`, and image work kept going afterwards, so it is the second line to follow.

**Read from the stack, not shown.**
- `_CLInternalPerformMigration` is a frame in the shared cache (dsc), and `func_1943c5f14` is an unnamed cache function that makes the sync NSXPC call. The caller `main+0x3bfe0c` is within 256 MB above the main header, which is what `main+` means (`switch_stall_user_where`), so it need not be in the wrapper binary: the wrapper's earlier offsets were under 0x100000, this one is about 3.9 MB. A plug-in loaded after the executable can sit there. Which image it is has to be read on the Mac; `clmig_report.sh` lists the binaries that import `_CLInternalPerformMigration`.
- The port state says a server took the request and has not replied, as for SpringBoard. It does not name the server. That the server is locationd is a guess until the service name from the disassembly says so.

**Not known and not claimed:** the service name, selector and protocol of the call; whether locationd runs, crashed or restarted in this run; what Core Location's migration needs to finish; whether the SpringBoard check-in depends on this chain.

**Decision conditions for the report.**
- The disassembly names a Mach service: look that service up in the launchd plists on the volume and in the log. If no plist registers it, the missing job is the first finding. If one does and the process never appears, look at how launchd starts it here. If it appears and has no CPU and no chain, it holds the reply or is itself waiting; read its threads.
- The service is not locationd: drop locationd from the plan.
- locationd appears with a crash or pid changes: read its crash group first.
- Nothing in the log names locationd at all: SwitchProc did not watch it (it does since the section "locationd in SwitchProc"), and SwitchStall chains only name processes they reach. Adding a family is a small change (alias, `SWITCH_PROC_NAMES` 6, tests) but only for a confirmed destination.

**Emulator and Erista differences.** The repo overlay has no Core Location, location or locationd entry, so nothing in our own tree changes its behaviour. No concrete fix is proposed: without the service, the responder and the failing step, any candidate would be a guess about hardware or state.

**Tooling.** `tools/emu/clmig_report.sh out/emu/<run>` (reads files only) runs the wrapper report for rounds 14 to 21, then the frames of `0xc6c` resolved, the disassembly around its Core Location frames, the binaries that import `_CLInternalPerformMigration` with their call sites, locationd in the log and on the volume. `proc_rounds`: `--crashes [NAME]` groups the pc, lr, register and frame lines (no pid) under their header; `--mentions NAME`; `--pids` matches a part of a name, which fixed the empty datamigrator section (the kernel name is `com.apple.datami`).

### CoreLocationMigrator and locationd (Mac 2026-12-03 23:27 JST `clmig_report.sh`; design here, unbuilt)

**Measured on the Mac.**
- `/System/Library/DataClassMigrators/CoreLocationMigrator.migrator/CoreLocationMigrator`, 68912 bytes, is the only binary found that imports `_CLInternalPerformMigration`. `0x3e08: bl _CLInternalPerformMigration`, `0x3e0c: nop`.
- `func_1943c5f14`: `0x1943c5f84 add x2, sp, #0x18`, `0x1943c5f88 bl 0x19448b4a0`, `0x1943c5f8c ldr x8, [sp, #0x48]`. To read: `0x19448dc00`, `0x19448b480`, `0x19448e600`, `0x19448b4a0`, and the completion block candidate `0x1943c612c`.
- locationd: pid 63 started, 0 SwitchCrash records, binary and LaunchDaemon plist present, RunAtLoad true, MachServices `com.apple.locationd.spi`, `com.apple.locationd.synchronous`, `com.apple.locationd.registration`. Sandbox denies seen: `com.apple.fairplayd`, `com.apple.StatusKit.local`.

**What the numbers support.** The frame `main+0x3bfe0c` minus the return address `0x3e0c` of that `bl` is `0x3bc000`, a multiple of the 16 KiB page. The match is exact at the instruction after the call, and the migrator is the only importer. That makes it very likely that the plug-in was mapped at main header plus `0x3bc000` (its own base taken as 0), and it is not proof: the mapping itself was not read. The target of the call is not shown by this: the connection's Mach service is still unknown, and so is the selector. Three services exist in locationd's plist; which one this call uses is not established. Whether the sandbox denies matter is not known; they are not changed.

**How to confirm the load address without changing anything.**
1. The same delta in every wrapper frame that falls in this plug-in (other threads, other rounds, the `dsc`-free `main+` frames of the wrapper): each `main+X` with `X - delta` inside the migrator's text and on a return address (the instruction after a `bl`) is one more agreement. `clmig_static.sh` prints the segment sizes the check needs.
2. A one-time kernel read of dyld's image list: `task->all_image_info_addr` and `all_image_info_size` exist in both xnu-10063 and xnu-12377 (`osfmk/kern/task.h`), and the structure behind them (`dyld_all_image_infos`) lists each image's path and load address. Design only: a try-locked, bounded `copyin` of that structure when a wrapper thread is reported, printing the plug-in image's path and load address once per pid. The structure's layout is dyld's, so the offsets belong in the per-build tables, not in code shared by 17 and 27. Not written.

**Static procedure (one command).** `tools/emu/clmig_static.sh [RUN]` reads the migrator around the call and prints the delta check; reads the six cache addresses (symbol and 60 instructions each); disassembles all of `func_1943c5f14`, names every `bl` target (the cache names `objc_msgSend$selector` stubs, so a selector shows up as a symbol), lists lines that name `initWithMachServiceName`, `setRemoteObjectInterface`, `interfaceWithProtocol`, `synchronousRemoteObjectProxy` or a `com.apple` string; looks the three service names up in the cache; and on the locationd binary lists the Objective-C selectors and classes that mention migration, synchronous or registration, the service strings, and the plist. What is expected from it and not yet seen: the service name (item 3), the selector and class (item 2), the locationd method (item 4). If a step needs a tool that is missing it says so and the rest runs.

**The completion block (item 5, not done).** The block at `0x1943c612c` is the candidate. What decides when it runs is the reply path of the call or a callback from the server; the disassembly of `0x19448b4a0` and the blocks it copies is where to read it. Nothing is concluded here.

**Fix candidates (items 7 and 8).** None. Without the locationd method there is nothing to say about the files, devices or services it depends on, and the repo overlay has no Core Location entry to compare with. The sandbox denies are left as they are until the method's own dependencies show a connection. Decision conditions: if the method waits on a service that the volume has no job for, the missing job is the finding; if it waits on a file or store, check its path and creation in the guest; if it only answers after hardware or a network event, the next question is whether this board model reports it; if it answers at once and the wrapper still waits, the reply is lost between the two and the port state is the lead.

**Watching locationd in the next run (design, items 10 to 12).**
- What the existing per-task code already gives for any named process: CPU and its increment, each thread's state with the wait chain, the user frames, and a thread reported again only when it changed. That is the locationd CPU, waits, stacks and chain asked for; no new kind of record is needed.
- Cost. A sixth name takes the round's 47 thread lines as 7 per process instead of 9 when all six are present: the thread quota falls from 5 to 3 for each. Only changed threads are printed, so the real cost is smaller, but backboardd, datamigrator and lsd would lose room at the same moment.
- Proposal: a late family. locationd joins from 350 s of uptime (about the 12th round, where the late reserve of 240 lines starts), not before, so the early rounds stay as they were. It is picked as one of the places of the fair selection and, from then, the four processes already seen in a quiet state (no CPU and no thread change since their last report) give up their place to it first. The 600-line total and the 240 reserve are unchanged.
- Code: one alias row (index 5), `SWITCH_PROC_NAMES` 6, a clock field for the family's first round, and tests: not selected before 350 s, selected after, does not displace a changed thread of another process, total still 600, a look-alike name is not matched. The version split is not needed: the names are the same on both builds.
- Written after the static result, see the next section (the design there differs: the watched process's lines are added to the round, not split from it).

### locationd in SwitchProc (Mac 2026-12-04 00:42 JST static results; code and host tests here, unbuilt)

**Measured on the Mac (static, `clmig-static.txt`).** locationd has these method candidates: `performMigrationWithReply:`, `performMigrationWithReplyBlock:`, `notifyMigrationPerformed`, `supportsMigrationSync`. The completion block at `0x1943c612c` was read, and CoreLocationMigrator returns 1 after `_CLInternalPerformMigration` returns. Not shown: that the call goes to locationd (the Mach service of the NSXPC connection), which of the three services it is, or why the reply does not come. locationd is a hypothesis to check, and the watch below is how.

**What the code does** (`kernel/switch/diag/proc.[ch]`, DEVELOPMENT or DEBUG only, no change to any process, IPC, scheduler or sandbox):
- `locationd` is family 5 (`SWITCH_PROC_NAMES` 6), the watched one (`SWITCH_PROC_WATCH_FAMILY`). It is read once in the first round that sees it, so there is a state from early in the boot, and again in every round from 350 s of uptime (`SWITCH_PROC_WATCH_FROM_NS`), which is when the wrapper's long wait began. Between the two it is not a candidate and costs no lines and no references. If its pid is forgotten by the pid table (32 entries) it counts as new and is read once more.
- The other five families are always candidates. Their share of a round is computed without locationd (`tasks` counts the chain only): six places still get 7 lines each and five get 9, as before.
- locationd's own turn adds `SWITCH_PROC_WATCH_LINES` (8) to the round (`switch_proc_round_lines(true)` is 56): a header, 4 thread lines, the second frame lines of 2 threads and the note, from the same code that reports the chain, so it gives CPU and its increment, each thread's state, wait and chain, and the user frames, a thread printed again only when it changed.
- The places per round are 7 (`SWITCH_PROC_TASKS`): the six of the chain (five names and one more of the many) and locationd.
- The 600 line total and the 240 lines kept for the rounds after the twelfth are unchanged and still checked: a test fills the budget with 56-line rounds and shows the total holds and at least 4 late rounds are whole.

**Host tests here.** `xnu_proc_test` 39 by hand (32 before, plus: the family and its look-alikes, first read and 350 s, round lines and the chain's share, selection with seven places, the late budget, and the two source checks that a round takes no reference to a process it will not look at and that locationd has its own quota). 12 mutants of the new code, each one killed. `proc_rounds_test` 44.

**Hold 600 and the report.** `tools/emu/hold600.sh` runs, in order: the four host tests with the cache off, the kernel build and the 600 s hold (`bazel run //tools/emu:check`), and `proc_wait_report.sh` on the new run. The report now also prints, for locationd, `--rounds-of locationd`, `--mentions locationd`, its records, and the number of SwitchProc lines in all.

**What to look for in the new run (decision conditions).**
- `--rounds-of locationd`: one early round and then rounds from 350 s. No early round: the first sight failed or the name did not match (compare the name the kernel shows). Rounds before 350 s other than the first: the eligibility is wrong.
- locationd threads at 372 s to 583 s: if one is blocked with a chain that ends in a process, that process is the lead. If its threads are idle in a run loop with no chain and the wrapper `0xc6c` is still blocked, the reply is not pending in a thread of locationd that the kernel can show; then the question is whether locationd has the request at all, which this watch cannot say.
- If locationd shows CPU or a chain into the wrapper or lsd, read the chain first.
- The SwitchProc line count stays at or under 600, and the chain's records (backboardd `main+0x81e90`, datamigrator, wrapper, lsd, installcoordinationd) are still present in the late rounds.

**Version split.** The names are the same on both builds and nothing in the change reads xnu-10063 or xnu-12377 data, so no per-build table is touched. The 27 kernel was not built.

### locationd waits on bluetoothd (Mac 2026-12-04 01:52 JST, run ios17-erista-20261204-011717, kernel `7966eb6aa`; code reading here)

**Checks.** Ancestor check 0, Mac Bazel 4 of 4 pass, iOS 17 kernel and Erista package built, hold 600 finished. GUI: display-active 43596 swaps, best 59.9 per second; Boot Complete missing; pixels missing. SwitchProc wrote 496 of 600 records, 3 cut, 13 datamigrator frame lines not written.

**Measured: locationd.** pid 63, first read at 14.2 s, then at 371.8, 401.9, 432.1, 462.1, 492.1, 522.2, 552.3 and 582.3 s (the 350 s rule works: one early read, then every round). Final CPU 5255 ms. Thread `0x42d`, port `0x8842a9a3211f1a17`: at 462.1 s blocked 102.8 s with CPU 1132 ms, waiting for `[351]` thread `0x1044`; at 582.3 s blocked 222.9 s, CPU still 1132 ms. The threads `0x42c`, `0xebc`, `0xa86`, `0x15f` depend on `0x42d`. Another thread's chain ends at "the thread was terminating". At 522.2 s and 582.3 s the same port is recorded with its receive right in transit, queued at launchd[1]. bluetoothd[351] has a SwitchCrash record: "Bluetooth fatal error - crashing", build release, reason 1201, signal 6.

**Not shown.** That the bluetoothd crash or this wait blocks the Core Location migration, or the Boot Complete; that locationd's wait is the reply the wrapper's `0xc6c` waits for. The two are only seen in the same run.

**Read in this tree (not run).**
- The Erista has no board features, so the kernel does not start SwitchBluetooth (`SwitchRootBoot.c`: WIRELESS gates it) and the control `com.apple.uart.bluetooth` that bluetoothd's HCI transport opens does not exist.
- bluetoothd, its HCI transport environment and the BlueTool stand-in follow only the boot-arg `switch-no-bt` (`kern_exec.c`: `native_switch_exec_environment` and the launchd policy in `native_switch_watchdog_policy`; the comment there says that without the driver bluetoothd has no controller and stays disabled, and audiomxd with it). On the Erista the arg is not set, so bluetoothd and audiomxd run with a transport that points at a control that is not there. That is a gap between the intended rule (no driver, no bluetoothd) and what the Erista gets. A bluetoothd that starts without a controller and ends with "Bluetooth fatal error" fits it. Not established: that the error is that, what 1201 means (it is not a value this tree names), and that it matters for the migration.
- The gap is the compatibility piece that is missing for the Erista. No fake success is the way to close it: the stand-in already answers bluetoothd's boot requests without hardware, and the honest answer for a board with no controller is no bluetoothd.

**Candidate change, not made.** Let the kernel's Bluetooth policy follow whether the driver will start: `with_bluetooth` true only when `switch-no-bt` is not set and the board has WIRELESS, in the policy writer and in the exec environment, in both kern_exec.c trees (17 and 27). OLED behaviour is unchanged (it has WIRELESS). Reasons it is not made yet: the cause is not established, it changes which daemons run on the Erista (audiomxd too), and the same experiment can be had now with the existing arg and no code change: `--bootargs "switch-no-gpu switch-no-bt"` on the Erista. That run is the next test of the idea; this turn needed no new run.
- Reading of that run: if `0x42d` does not wait on a bluetoothd thread and the wrapper's `0xc6c` leaves its wait, the bluetoothd dependency is real and the change above is the fix. If locationd and the wrapper still wait the same way, bluetoothd is not the block. If something else new appears (audiomxd absent changes SpringBoard), read that first.

**The receive right in transit at launchd.** A message that carries the right is queued to launchd[1] and not yet received. A sender to that port then queues behind it and waits, which fits a reply that does not come, but it only says launchd has not taken the message: whether launchd is busy, or waiting itself, is not seen (SwitchProc does not watch it). The report prints the records that name launchd[1].

**Tooling.** `tools/emu/locationd_report.sh out/emu/<run>`: every locationd thread (including `0x42c`, `0xebc`, `0xa86`, `0x15f`, `0x42f`, `0x602`, `0x48f`) by round with whole frames resolved against the cache and locationd; who waits for whom; the four cache frames of `0x42d` with a short disassembly each; `main+0x19743c0` and `main+0x8791ec` against locationd's segments and symbols, its loaded images and the location bundles on the volume (a `main+` offset past the executable's last segment is in a plug-in or library; the load address is not known, so the report does not pretend to name the function then); bluetoothd's crash groups with whole addresses resolved, the strings and the uses of 1201 in its binary; the port and launchd records; and whether the guest had a Bluetooth driver at all. `proc_rounds`: `--tids NAME`, `--waits NAME`; a reader that closes the pipe first no longer gives `BrokenPipeError`.

### Is the sync reply the same thing as the held completion block

Two readings:

1. Same thing: BSXPC turns the block argument of a method into the reply. The server's pending route keeps that block in `_lock_checkinCompletionsBySystemApp` and the client stays in `sendSynchronouslyWithError:` until the server calls it. Then `message sent: no` on the client's reply port is the pending block, and the kernel and the static picture are one fact.
2. Different: the sync call returns on a first acknowledgement and the block is called later, by another message. Then the observed wait is not the pending route.

What decides it, all read-only:

- In `_checkIn`: the argument passed as `w2` to the selector (a constant, or a value read from something), and what the `completionBlock` does (a flag, a semaphore, a group).
- In BoardServices: how `BSXPCServiceConnectionProxy`'s block handles a method whose last argument is a block: the strings and Objective-C info of `BSXPCServiceConnectionMessage` (a reply, a reply block, `sendReply`) and the invoke function of the proxy block (`+2004` frame).
- In backboardd: the invoke function of the wrapper block built before `0x1000714d8`, and what it calls: a BSXPC reply (reading 1) or something else.
- The kernel fact that supports reading 1 already: `message sent: no`, `link lost: yes`, state NO_LINKAGE means the server finished the event and queued nothing to the reply port.

Commands for the Mac (the flags are those of the current ipsw documentation; `ipsw macho disass --help` confirms them for 3.1.756; `--cache` is for cache addresses and is not used on backboardd):

```sh
SYS=/tmp/switch-system; BBD=$SYS/usr/libexec/backboardd
ipsw macho disass "$BBD" -a 0x10007130c -c 160 > handler-head.s    # prologue to the route test: what w25 is
ipsw macho disass "$BBD" -a 0x1000714a0 -c 60 > handler-immediate.s # the block built before 0x1000714d8
ipsw macho disass "$BBD" -a 0x1000714e0 -c 60 > handler-pending.s   # the pending route and 0x100071554
ipsw macho disass "$BBD" -a 0x1000229e4 -c 60 > migration-block.s
ipsw macho disass "$BBD" -a 0x100081e50 -c 60 > migration-run.s
ipsw dyld macho "$DSC" BoardServices -o > bs.objc
grep -n -i "BSXPCServiceConnectionMessage\|reply" bs.objc | head -40
```

Read: the instruction that sets `w25` (from `w2`, `x2`, or a load), the address of the invoke function stored into the stack block before `0x1000714d8` (`adrp`/`add` into a literal), and the first calls inside that function.

### Not established

That the wrapper block's call of the original completion block is the sync XPC reply; that migration is the cause; that the migration is incomplete; that backboardd is the process the kernel would have named (the plist says so, the kernel did not record it); that the immediate and pending routes are what the offsets name; that the wrapper starts and the SpringBoard waits are linked. No IPC, migration, check-in or Boot Complete behaviour was changed, and no user-space binary.

## M6 reached on the emulator: the lock screen (Mac 2026-12-04 10:03 JST, reported; plans written here, nothing built or run)

**What was observed.** On the Erista package in the emulator, with the boot-args `switch-no-gpu switch-no-bt`, System Boot Complete was reached and a real screenshot, looked at by the owner, shows the iOS lock screen with the clock, the date, the battery indicator and the home indicator. The same board with only `switch-no-gpu` (the hold 600 run of `7966eb6aa`) never reached Boot Complete. The text match for "System Boot Complete" is not the pass mark; the frame is.

**What it is and is not.** It is an emulator result on the Erista ADT, where the kernel runs as the unknown board with no features (`tools/emu/README.md`), not the Erista row and not the device. M1 to M7 on the device are still "never run" in the table above. SpringBoard's lock screen is shown; the home screen is not, and nothing has been unlocked.

**What `switch-no-bt` changes (read in the tree).** Four things at once, so the run does not say which one mattered, and it does not show that Bluetooth alone was the cause:
- bluetoothd's launchd job is disabled, so no bluetoothd crash loop (reason 1201) and no wait on its threads by locationd;
- audiomxd is disabled with it (`with_audio = with_bluetooth` in `native_switch_watchdog_policy`), because its Bluetooth plug-in retries bluetoothd's service in a tight loop;
- the BlueTool stand-in is hidden from the overlay and bluetoothd's HCI transport variable is not set;
- on iOS 17 the stand-in is the only thing that starts `switch-appregd` and the shader compiler, so neither started in this run (`overlay/manifest.json`).
A run that separates them needs a debug-only split of the audiomxd rule, which is not worth writing unless the permanent change below shows a surprise.

### Pinning the run

`bazel run //tools/emu:pin_run -- out/emu/<run> --commit <sha> --also <kernel> <package files> <card image> --archive <dir>` writes `RUN/known-good.json`, prints the same as a table, and copies the logs, json and frames (files up to 8 MiB) to `<dir>/<run>`, outside the repository. It records the boot-args and board of the run, the verdicts of `gui.json` (boot-complete, pixels, display-active, springboard), and the sha256 and size of every file in the run and of the extra files. A run does not record the commit it was built from: give `--commit`, or the manifest says HEAD was assumed. Run name, commit, kernel hash and artifact hashes were not in the report, so none is written here; paste the table into NOTES when it exists. Host tests: `pin_run_test` 6.

The known good configuration, as far as the report says: `--kind=ios17 --board=erista`, `--bootargs "switch-no-gpu switch-no-bt"`, `until gui`. Nothing on this list changes until a replacement run matches or beats it (same frame verdict, Boot Complete, no panic).

### Unlock and touch in the emulator (investigation)

- The Erista guest cannot take touch: the board has no features, so `SwitchTouch` is not started (`SWITCH_FEATURE_TOUCH`), whatever is injected. Turning the bit on is a feature change that this plan does not allow, so Erista unlock is blocked on that and is a device-introduction item.
- The emulator has a touch model for the OLED (`patches/0012-ftm4cd60-touch.patch`, FTM4CD60 on I2C3 0x49). It takes QEMU's absolute pointer, button and multi-touch events and scales them into a 1280 by 720 landscape frame. `0019-tegrax1-peripheral-wiring.patch` picks `ftm4cd60` for the OLED board and `ftm3bd56` otherwise; whether the `ftm3bd56` model reads input at all is not in this tree (it is in the QEMU fork): check with `grep -n qemu_input_handler hw/input/ftm3bd56.c` in the built QEMU source.
- QMP is already open on each run (`tools/emu/monitor.py`, a unix socket per run). An unlock is `input-send-event` with an absolute x and y in 0 to 32767 and a left button down, a series of moves up the screen, and a button up; iPadOS unlocks a lock screen with no passcode by a swipe up from the bottom edge. The kernel has a portrait-native display path (`drivers/NativeMobileDisplay/SwitchPortrait.h`), so the mapping of the touch frame to the screen has to be read before coordinates are chosen.
- Plan: (1) an OLED board run to the lock screen with the same boot-args, which is the board with a touch driver and model, to prove the path; (2) a small `--then-swipe` step in `check --until gui` (after the lock screen frame it sends the event list, waits a few seconds and saves `shot-unlocked.png`; `gui.py` judges that the frame changed); (3) the event list is a pure function with host tests and a fake monitor, since QEMU is not here. Written as a design only; whether the OLED board reaches the lock screen in the emulator at all is not known from this report.

### Permanent fix: the Bluetooth policy follows the board

**The mismatch.** Three places read the boot-arg `switch-no-bt` and nothing else: the launchd disabled policy and the HCI environment in both `kern_exec.c` trees (xnu-10063 and xnu-12377, `native_switch_watchdog_policy`, `native_switch_exec_environment`) and the overlay gate in `diagnostics/switch/SwitchRawMount.h` (the stand-in's directory is hidden when the arg is set). The driver those three depend on is gated by the board's WIRELESS feature (`SwitchRootBoot.c`), which the Erista and the unknown board do not have. The comment in the policy already states the intent: without the driver, bluetoothd stays disabled.

**Design.**
1. One predicate, written once, `switch_bluetooth_wanted(arg_set, features)`: true only when the arg is not set and `features` has WIRELESS. A kernel function returns it for the current board (`switch_board_has(SWITCH_FEATURE_WIRELESS)`), declared in each xnu tree the way `switch_watchdog_ready` is.
2. The three call sites use it: `with_bluetooth` in the policy, `bluetooth` in the exec environment, and the gate test in `SwitchRawMount.h` (the name `switch-no-bt` counts as set when the predicate says no). No other place parses the arg.
3. Both trees get the same change; the 17 kernel is the one built and run first. The per-build tables are not touched: the change reads the board, not an IPSW value.
4. One line when it takes effect on a board without the feature, in the same style as the existing `SwitchRawBoot: audiomxd stays disabled` line.

**Effect on the known good run.** For the Erista (arg unset, no WIRELESS) the result is exactly what `switch-no-bt` gives today: the same policy bytes, no HCI environment, the stand-in hidden, audiomxd disabled. So the Erista without the arg should reproduce the pinned run, which is the test.

**audiomxd and the rest.** audiomxd follows Bluetooth by this rule, so on the Erista it stays off even when an AUDIO feature exists, until its Bluetooth plug-in no longer needs bluetoothd. That is a limit to write down, not hide. The stand-in's other jobs, `switch-appregd` and the shader compiler on iOS 17, are lost with it; a launch path for them that does not depend on BlueTool is needed before deploys that change apps work on any board without Bluetooth, including the Erista. iOS 27 starts them from launchd already. Where launchd can start a job on iOS 17 from a plist we control is the open question (the Data overlay's plists are not read, the header of `BlueTool.c` says why); list candidates with `plutil -p` over the volume's LaunchDaemons for jobs with RunAtLoad that nothing on the Erista needs, on the Mac.

**Tests.** A truth table for the predicate (arg set or not, WIRELESS or not, the unknown board), a source test that the arg name appears only in the helper in both trees and in the gate code, the OLED and Erista emulator runs (below), and a source test that the line is printed only when the arg is not what disabled it.

**Status.** Written for both trees (next section). Not built or run here.

### OLED regression

- The predicate is true for any board with WIRELESS, and the OLED row has every feature (`SWITCH_FEATURES_ALL`). With the arg unset the result is the same as before; with the arg set it is the same. The OLED's policy file and exec environment are byte-identical, which a test can check by running the policy writer with the OLED's features and the old rule side by side.
- Timing: the board row must be resolved when the Data overlay is mounted and when launchd's policy is written. Both are after the platform expert has parsed the device tree; the exec path runs for processes started after that. One check is still needed in the source: that nothing evaluates the predicate before `switch_board_current()` has a row, because the unknown board would then read as no WIRELESS on an OLED.
- A mismatch in the emulator: the Erista run is the unknown board, the OLED run the OLED row. The comparison runs are `--board=oled` before and after (points.json, `--compare`) and the Erista run without the arg against the pinned one.
- The 27 tree is unbuilt here and in the emulator: its check is a build and the same two emulator runs, not a reading.

### Device introduction plan (owner decides each step; nothing is done from here)

Not allowed from this plan: real-device runs, SD copies, `boot` 1, feature bits, and any waiver of the T3 and T4 conditions. The plan is what comes before each of those.

| Step | What | Gate |
| --- | --- | --- |
| 0 | Pin the run (manifest above), then record the commit and hashes | none, host and Mac |
| 1 | The Bluetooth policy change and its two emulator regression runs (Erista without the arg equals the pin; OLED unchanged) | emulator only |
| 2 | A launch path for appregd and the shader compiler that does not need BlueTool on iOS 17 | emulator and design |
| 3 | Unlock proof on the OLED board in the emulator (swipe, home screen frame) | emulator only |
| 4 | The Erista on the Erista row, not the unknown board: HIDREV major 1 in the model and `boot` 1 (`tools/emu/README.md` says the emulator refuses it) | needs the owner: `boot` 1 |
| 5 | A first device boot of this kernel with features 0 and `boot` 0 on a card the owner prepares, the person at the console holding POWER, a short run | owner: device run, T3 and T4 conditions as in `ERISTA_FIRST_XNU_BLOCKERS.md` |
| 6 | Features one at a time, in the order the device needs them: touch (the Erista's controller, modelled as `ftm3bd56`; a driver for it is not known to exist), battery and charger, thermal and fan, USB, audio, wireless, GPU | owner: feature bits, each its own run |

Open items that stop a device run, from the tree: (1) hang recovery is open (`ERISTA_T4A_RESET_PATH.md`); (2) fan control is unwritten (T3), so a long run has no thermal control; (3) the A57 clock and voltage at handoff, the SD interrupt under XNU (`SDMMC1 interrupt held off`) and interrupt delivery have only emulator evidence; (4) the emulator's Erista is the unknown board, so Erista-only code has not run; (5) the panel and the display controller are a model, and the CPU renderer's speed on the real A57 is not measured; (6) with all features off the device has no touch, no USB, no battery information, no sound and no network: the lock screen cannot be unlocked on it until step 6's touch exists; (7) the card's install path (hekate payload and files) is untested on hardware with this kernel; (8) the emulator uses an instruction-counted clock and a WDT4 model that was built to fit it.

## Known good run and the Bluetooth policy change (2026-12-04, written here; kernel builds, hashes, emulator runs and Bazel not run in this sandbox)

### The pinned run (facts from the Mac, given by the owner)

| Fact | Value |
| --- | --- |
| Run | `ios17-erista-20261204-020738` |
| Commit | `a88406efa79a3ce25f1e0d193d513ffdc3128fd0` (not assumed, tree clean) |
| Board, bootargs | `erista`, `switch-no-gpu switch-no-bt` |
| System Boot Complete | 491.8 s, pixels direct |
| Display | 33976 display-active swaps, best 59.9 per second |
| SpringBoard | PID 26 at 11.0482 s |
| Lock screen | seen by eye |
| Files | 28, 294602483 bytes hashed. `outside_the_run` is empty, so the identity of the external kernel file is not confirmed |

SHA-256 of the key files are in `tools/emu/known_good.json`: `bl31.bin`, `bl33.bin`, `card-fat.img`, `kernel.log`, `screen.png` and `shot-boot-complete.png` (the last two are the same bytes). The other 22 hashes are in the run's own `known-good.json` on the Mac and are not copied here.

`bazel run //tools/emu:verify_run -- DIR [--manifest RUN/known-good.json]` compares a run or a backup of it with that file. It writes nothing. A file over 8 MiB is missing from a `pin_run --archive` copy and shows as absent. Exit 0 means every listed file is present and identical.

This is the emulator on the unknown board path, not the Erista row and not the device.

### The change

`switch_bluetooth_wanted(arg_set, features)` (`kits/SwitchBoard/SwitchBluetoothPolicy.h`) is true only when `switch-no-bt` is unset and the board has WIRELESS. `switch_bluetooth_wanted_now` (`diagnostics/switch/SwitchBluetoothPolicy.c`) feeds it from `switch_board_current()`. In both XNU trees `native_switch_bluetooth()` in `kern_exec.c` replaces the two direct reads of the arg (exec environment, launchd policy), and `SwitchRawMount.h` treats a board without WIRELESS as the arg being set for the overlay gate. Nothing forces a feature bit.

Results by board:

| Board | Arg unset | `switch-no-bt` |
| --- | --- | --- |
| OLED (all features) | Bluetooth runs, as before | off, as before |
| Erista row, unknown board (emulator) | off, now the same as the pinned run | off |

Timing: the board is read from HIDREV, ODM4 and the device tree compatible list. The launchd policy is written and the first exec happens after the platform expert has parsed the device tree. Nothing calls it earlier. The registers and tree are the same ones `SwitchRootBoot.c` already uses for its driver list.

Effect on the stack with Bluetooth off (the pinned run had the same): bluetoothd's job is disabled, its HCI variable is dropped, audiomxd is disabled (it follows Bluetooth), and the BlueTool stand-in is hidden from the overlay. On iOS 17 the stand-in is also the only start of `switch-appregd` and the shader compiler, so they do not start. Audio and those two need another launch path before the Erista has them. With Bluetooth off the kernel prints `SwitchRawBoot: bluetoothd stays disabled: the board has no WIRELESS feature`.

Bazel on the Mac found two build file errors in the first version (14 of 16 targets passed): the test includes `SwitchBluetoothPolicy.c` as one unit, so it is an `additional_compiler_inputs` entry, and `verify_run_test` imports `tools.emu.verify_run` with `emu_lib` as its dependency. Both are fixed in the build files only; the policy and the hash comparison are unchanged.

Tests: `switch_board_test` has a truth table, the OLED unchanged, the Erista row, the unknown board and an unreadable board. `bluetooth_policy_source_test.py` checks that the arg is parsed in one helper in both trees, that the trees agree, and the gate. They pass on the host shim here. Whether the Erista without the arg now matches the pinned run is the Mac's emulator comparison, using `verify_run`.

### Regression after the policy change (Mac 2026-12-04 10:53 JST, reported; d52b80e66)

Bazel 16 of 16. Erista emulator run with `switch-no-gpu` only: SpringBoard 11.17 s, backboardd 21.205 s, 35246 display-active swaps (best 59.9 per second), SpringBoard back from the long wait at 484.183 s, System Boot Complete 493.3 s, pixels direct, 775 colours, no restart. The pinned run reached Boot Complete at 491.8 s. The owner looked at the new `screen.png` (2026-12-04 10:58 JST): the iOS lock screen is drawn correctly, with the clock, the date, the battery indicator and the home indicator. So the lock screen on the emulator is reproduced without `switch-no-bt`. The log line for the board-driven Bluetooth disable is still to be checked. The OLED regression is still open. The OLED regression and the device preparation are in `ERISTA_DEVICE_INTRO.md`.

### What the lock screen needs, and the gap to the device

On the emulator it needed: a display with pixels written, the GPU off, no Bluetooth stack, no touch. The device additionally has a real SD card at interrupt-driven speed, a real watchdog and no instruction-counted clock. The four Erista facts that are not settled are unchanged: hang recovery is open (`ERISTA_T4A_RESET_PATH.md`), fan control is unwritten (T3, `ERISTA_T3_FAN_DESIGN.md`), the only thermal reading is one TMP451 one-shot (`ERISTA_T2_RESULT.md`, PASS), and the stop path after XNU owns the core is unproven. Device results reusable as they are: T1-R, T1-T and T1 v3 (buses, TMP451 ID `55`), T2 (one sensor write, PSCI reset back to hekate), T3-R and T4-R (reads and return only). Nothing here approves a run. The steps in the device plan above stay in that order, and steps 4 to 6 stay with the owner.

### Unlock on the OLED emulator (design only)

The OLED board's FTM4CD60 takes QEMU absolute pointer and button events through QMP `input-send-event`; an upward swipe is a button down, a run of absolute moves and a button up. The Erista guest has no touch feature, so unlock is an OLED check and not a blocker.

## Stages

Order follows the owner's priority list. "Reusable" means shared with the OLED build unchanged.

### 1. XNU init and VM init (M1)

- Implemented: stages 1 to 6 marks in `start.s`, stages 7 to 21 in `switch_diag_early_stage`, `XNU VM INITIALIZED` text, `switch_stop_after_vm` timed reset. Trace builds only (`--//kernel:early_trace=true`). The 4 KiB `TCR_EL1` value in the built kernel was read from the binary.
- Built: trace kernel and the Erista package (`//boot:erista_package`) per the Mac records in `ERISTA_XNU_HANDOFF.md`. Not rebuilt at this commit in this session.
- Host verified: loader gate tests, ADT audit, `switch_board_start_source_test`; the emulator reaches the OLED equivalents.
- Device verified: nothing under XNU.
- Reusable: all of it. The kernel is built for the generic `BCM2837` board config, not an Apple family, so Apple-only register blocks are compiled out.
- Erista specific: the repeating random seed (no SE2), one-core ADT, A57 clock and voltage at handoff (unknown), `ID_AA64MMFR0_EL1`, `MPIDR_EL1` as XNU sees them (unknown), MC and carveout rows (measured at loader level).
- Depends on: loader handoff (device verified at loader level), `boot` gate and the owner's run approval.
- Without a device: ADT, page-table setup, early-memory stages and the stop path can run in the emulator. A57 behaviour cannot.

### 2. Interrupts and timer (M2, then M3)

- Implemented: `ArmGIC`, `ArmCpu`, architected timer use in `start.s`; `ArmDTPlatform` publishes from the ADT.
- Built: yes as part of the kernel. Host verified: the emulator runs the OLED GIC and timer paths to launchd.
- Device verified: GIC-400 register reads and 19.2 MHz `CNTFRQ` at EL1 in the loader. No interrupt has been delivered on an Erista. A `wfe` wake under XNU's `CNTKCTL_EL1` is unmeasured.
- Reusable: GIC-400 is the same block on T210 and T210B01. The ADT carries the addresses.
- Erista specific: one core and no `/psci` node, so SMP stays off. Whether the ADT's GIC and timer description matches the T210 interrupt numbering is inferred from the OLED, not checked.
- Depends on: M1, M2. Without a device: GIC and timer logic in the emulator only.

### 3. IOKit init (M3)

- Implemented: `PE_init_iokit`, matching of `ArmDTPlatform` and `ArmCpu`, `NativeSwitchWatchdog` (no hardware in release), board thread. With feature mask 0 only the watchdog stub runs (`switch_board_has` gates the rest).
- Host verified: `switch_board_start_source_test`, emulator `--until cores`.
- Device verified: nothing.
- Reusable: all, with the mask at 0.
- Erista specific: the board row (`t210b01=0`, `sku=0`, `boot 0`, `features 0`). The sensor wait is already skipped without SENSORS.
- Depends on: stage 2. Failure evidence: panic text and the saved panic record only, since there is no serial.

### 4. Erista platform driver

- Implemented: the Erista board row, Erista ADT (`native_erista_adt.py`), loader carveouts per row, package target.
- Missing: any Erista-specific kernel driver. `SwitchPMIC` knows MAX77812 only and the Erista needs MAX77621, so the PMIC bit stays off. Charger (BQ24193, MAX17050) and the buttons path are unchecked against the Erista.
- Reusable: `TegraI2C`, `TegraGPIO`, `TegraSMMU`, `TegraAPBDMA`, `TegraHost1x` are T210 family blocks (unchecked against T210 differences).
- Erista specific: rails, TMP451 offset 0 instead of -12.5 C, fan and 5 V rules. These belong to the thermal work, which is frozen below.
- Depends on: stage 3. Needed for the home screen only if the display or SD path requires a rail the loader left on; whether it does is unknown.
- Without a device: reading T210 against T210B01 register differences from the TRM and Linux sources.

### 5. SD card driver (M4 part 1)

- Implemented: `NativeSwitchBlock` (publishes after IOBSD, one APFS partition required, UHS skipped when HIDREV major is below 2, CMD49 pair writes unconditional).
- Built: yes. Host verified: block and GPT logic, emulator `--until sd`.
- Device verified: SDMMC1 clock and reset and a sector 0 read, from the loader and U-Boot. Nothing under XNU.
- Reusable: the driver. Erista specific: HIDREV major 1 (UHS path off, `switch-no-sd-uhs` suggested), DMA coherency with `TegraSMMU` (unknown), the CMD49 decision.
- Depends on: M3. Without a device: emulator with an SD image; the emulator is not modelled for HIDREV 1.

### 6. APFS root file system (M4 part 2)

- Implemented: install and bootstrap tooling (`install/`, `bootstrap/`, `overlay/`, `NativeRamBlock` for the RAM-disk baseline), card gate that refuses writes outside the APFS partition.
- Host verified: package and installer tests; emulator `--until root`.
- Device verified: nothing. The card is written by the OS from here on, so every run needs a backup and a hash compare.
- Reusable: all of it. Erista specific: the card layout only if the loader's SD reference differs (rows 16 and 18 of `ERISTA_NATIVE_PORT_PLAN.md`).
- Open: whether the root can mount read only first is unknown.

### 7. Userspace and launchd (M5)

- Implemented: `SwitchBootstrap`, `bootstrap/`, overlay, `vm_init_before_launchd`, `load_init_program`, NVRAM controller, watchdog stub for launchd's events.
- Host verified: emulator `--until launchd` (OLED shape).
- Reusable: all. The iOS 17 userland is arm64 (j120ap, iPad7,1), so the arm64e translation in `translate/arm64e` is not on this path (the pretranslated pins exist for 24B119 only). `hw.cpufamily` reads 0 on a Cortex-A57; what userspace does with that is unknown, and the OLED build shares it.
- Depends on: M4.

### 8. Framebuffer and LCD

- Implemented: hekate leaves the panel lit and the loader keeps the framebuffer at `0xF5A00000`; the XNU text console and the early marks draw there. `NativeMobileDisplay` and `TegraDisplayFlip` drive scanout on the OLED.
- Missing: InnoLux panel init and PWM0 backlight back end for the Erista, and widening the `sc7Display` gate, which panics for non-OLED panels.
- Erista specific: panel type and backlight. Adopting the lit panel avoids the panel init; whether `NativeMobileDisplay` can scan out of hekate's framebuffer without a display driver init was not traced here (unknown).
- Device verified: nothing under XNU. Without a device: the display controller model under `tools/emu:dc_test` covers the OLED-shaped path.

### 9. IOSurface, compositing and GPU (M6)

- Implemented: `TegraGM20B` and `TegraGM20BMetal` bring the GPU up in stages M1 to M4; `SwitchAccelStub` and the boot-arg `switch-no-gpu`.
- Erista specific: GM20B on T210 needs different clock and rail checks (`TegraDFLL/platform.c:695`, `gpu_power.c:187`, `gpu_clock.c:131` are T210B01 only). The Erista GPU path is not started with the feature bit off.
- Device verified: nothing on any board for the pieces below Erista.

**Is there a path to the screen without the GPU?** Code level, unverified:

- With `switch-no-gpu`, `TegraGM20B` probe does nothing and `SwitchAccelStub` publishes an `IOAcceleratorES` with no `MetalPluginName`. The comment in the code says this ends QuartzCore's poll so Core Animation keeps its CPU renderer. `SwitchCpuScanoutCopy.h` and `NativeGOPPresenter.cpp` exist as the CPU copy into the scanout buffer.
- No record in this tree shows this path reaching a visible SpringBoard, on the emulator or a device. The emulator's GPU model draws nothing, so it cannot confirm it either.
- Treat it as a candidate to test, not as a working route. If SpringBoard or backboardd crashes on it, the rule in `CLAUDE.md` applies: find the missing contract and fix it at the source instead of stubbing the crashing component.

### 10. SpringBoard (M7)

- Implemented: layout metrics at the UI scale (`switch_ui_scale_sites_<build>.h`), app registration, the 720x1280 panel path from the OLED.
- Host verified: emulator gates stop at `launchd` and `gpu`; none reaches the home screen on an Erista-shaped model.
- Depends on: M5, M6. No separate Erista change is known beyond display and GPU.

### 11. Touch and peripherals

- Implemented: `SwitchTouch` (FTM4 family), `NativeHidInput`, buttons, sensors, Joy-Con, USB, Wi-Fi, audio for the OLED.
- Erista specific: the touch controller, its bus and its interrupt are unknown. The OLED's description must not be reused. Everything here stays behind feature bits and does not block the home screen picture.

## Critical path to SpringBoard

M1 then M2 then M3 then M4 then M5, then M6 and M7. The branches off that line:

- SD (stage 5) and APFS (stage 6) are on the line: no root, no launchd.
- Display (stage 8) needs only an adopted framebuffer for text, but the home screen needs either the CPU renderer or the GPU (stage 9).
- Erista platform driver (stage 4), touch and peripherals (stage 11) are off the line for the first home screen.
- A57 clock and voltage at handoff and the lack of any reset for a hang on a release kernel are risks across all runs. The run conditions in `ERISTA_FIRST_XNU_BLOCKERS.md` still apply, and T3 and T4 are not waived.

## What can progress without the device

| Work | Where |
| --- | --- |
| Erista ADT and board row checks against the real kernel's early and IOKit paths | host and emulator |
| Reading T210 against T210B01 register and clock differences for SD, display and GPU | source reading |
| Root image and installer for a card with one APFS partition | host tests |
| CPU renderer path: what QuartzCore, backboardd and `NativeMobileDisplay` need from the kernel with `switch-no-gpu` | emulator `--until display`, code reading |

Everything about A57 behaviour, interrupt delivery, SD under XNU and the panel needs the device.

## Frozen work

WDT, automatic recovery and fan control development is frozen. Nothing is deleted. The T3 and T4 documents, the diagnostic images with their hashes (`boot/diag/erista-diag-image-hashes.txt`), the host tests and the mutation tests stay in the tree and keep passing.

Resume when the owner asks. The state at the freeze:

- T4-R and T4-A1-R device passed; T4-A1 has tightened limits (200000 calibration reads, wait cap factor 1, 50 permille clock tolerance) and has not been run.
- T3 (temperature display and fan) has designs and read-only results; no fan write has been made.
- Recovery for a hang is open (`ERISTA_T4A_RESET_PATH.md`: where the console lands after a watchdog reset is unknown). Until then a hung run needs the person at the console holding POWER, which is not claimed as sure recovery.

## Not allowed from this plan

Real-device runs, SD copies, `boot` 1, feature bits, and any unconditional waiver of the T3 and T4 safety conditions. Each stays with the owner.

Final approval (owner, 2026-12-04 11:51 JST): T4-A1 once on the 2017 Erista HAC-001. Binary from `97931839f`, audit `f85e53302`, hashes in `boot/diag/erista-t4a1-package-hashes.txt`, package `~/t4a1-verified-97931839f`, procedure `85931ecda` (`ERISTA_T4A1_APPROVAL.md`). No rebuild, one run, no retry after an abnormal result. Scope is T4-A1 only; T3, T4 and XNU stay unapproved. The owner accepts that a POWER hold with an armed timer, the reset behaviour and the registers after the PSCI reset are unverified. The package hashes are checked again before the card is written; on any abnormal result the run stops and recovery and cause analysis come first. The card is written and the run is done by the owner on the Mac and the console; nothing has been run yet when this was recorded.

T4-A1 run result (owner's text report, 2026-12-04 12:14 JST; written here, host tests only): one run, no retry. BOARD ERISTA, EL1 STATE PASS, BOOT=0, RESULT PASS, PTV readback C003D090, CONFIG readback 00000785, STATUS 00000771 to 00000751, COUNT 119 to 117, TMRUS 500007 US, CNTPCT 500000 US, stopped and confirmed by read, STOP 0000, WRITES 6, READS 69067, back in hekate by itself with no POWER hold, 31.5 C after. Card: 90 old files matched, 7 of 7 inis stashed, package 4 of 4 OK, 0 missing, 4 added. The photograph did not reach the author, so the nine lines are not transcribed and `t4a1_screen.py` has given no verdict (a draft from the report alone is NOT_CLEAN: rows 1, 2 and the row 7 words are not reported). The card restore result is not reported. `t4a1_screen.py` now flags a row 7 without PTV and STATUS words (new tamper in the test, 6 tests pass; it passed silently before). Run record `boot/diag/erista-t4a1-run1.txt` holds only the reported values. This is not a WDT reset result and not an XNU result: no expiry was exercised. `ERISTA_T3_B_PREP.md` lists what step B has and lacks. No new MMIO step or device run is approved. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel.

T4-A1 formally complete (owner, 2026-12-04 12:22 JST; written here, host tests only): the owner's Mac judge gave `verdict=CLEAN_PASS`, exit 0, from the photograph. The card restore finished: 7 restored and verified, verify exit 0, 90 of 90 files equal by SHA-256 at the original paths, `_ini_stash` removed; card 32.0 GB (31952207872 bytes), FAT32, `/dev/disk14s1`, `/Volumes/NO NAME`. Once a storage of another size was recognised and the restore failed; after the right card was recognised it worked; the cause is not determined (an open note, nothing was written to the wrong device as far as reported). `boot/diag/erista-t4a1-run1.txt` is now `result=CLEAN_PASS`. The nine screen lines were not sent to the author, so the full screen is not a fixture; the reported measured fields are in `boot/diag/erista-t4a1-measured-fields.txt` and `t4a1_screen_test` substitutes them into the model screen (the other fields stay the model's) and requires a clean pass, and a flat count to fail (7 tests pass). What the pass shows: timer 5 and WDT0 count with no action bit set and stop when asked, with six writes. What it does not show: a WDT reset, bits 12 to 15 clear preventing every reset, a POWER hold with an armed timer, the registers after the PSCI reset, any XNU result; all stay unverified. Step B prep (`ERISTA_T3_B_PREP.md`, corrected: the TMP451 read is already measured in T2): two new `SwitchFan` host tests (the T2 raw words decode to 34312 and 31937 mC; a warming and failing sequence through `switch_fan_decide`), 11 tests pass, one mutant killed. No new device operation is approved, the T3 HOLD stands. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (the new BUILD data entry is unbuilt).

T4-A1 screen transcribed (owner, 2026-12-04 12:31 JST; written here, host tests only): the nine lines are stored as `boot/diag/erista-t4a1-run1-screen.txt` and `t4a1_screen.py` gives `CLEAN_PASS`, exit 0, on them here as on the owner's Mac. The earlier measured-fields file is removed; `t4a1_screen_test` now judges the real screen (exact record values) and requires a failure for each of six turned facts (flat count, expiry counted at the stop, stop still active, status not active, seven writes, short interval; 8 tests pass). The turn 'expiry counted at the stop' found a gap: the judge did not look at the expiry count in the stop row's STATUS. It does now (`an expiry was counted by the time of the stop`). New observation: the stop row reads STATUS `00000740`, not the `00000000` the model draws; bit 0 is clear and the expiry count (bits 12 and 13) is zero, so the judge passes it, but what bits 6, 8, 9 and 10 mean is not known and the model does not reproduce them. Other measured values: clock calibration 10002 us on both clocks (2452 reads in 10 ms), row 6 reads 66601, before-arm words all zero. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (the BUILD data entry now names the screen file).

Step B host work and WDT design (owner request 2026-12-04 12:35 JST; host tests only, no device operation). The Mac ran `dad6d20d6`: `Executed 1 out of 2 tests: 2 tests pass` (one test cached), recorded; T4-A1 verification is complete. New: `kits/SwitchFan/SwitchFanControl.h` (the loop from TMP451 bytes to a duty; fail-safe for busy, open, extended range, exactly 0 C, a drop over the owner's limit, a stale reading, a clock that went back, and a run of bad reads that asks for the stop path; 10 tests, 5 mutants killed, 1 equivalent survivor) and `kits/SwitchFan/SwitchFanAllowlist.h` (the T2 and T3 union: 31 addresses, 8 writable, each write limited to the words the sources name; 8 host tests with 7 mutants killed, plus `allowlist_sources_test.py`, 4 tests with 5 mutants killed, against `t2_regs.c`, `t3_regs.c` and `t3.h`). Limits are parameters with no default. No loader uses them yet. STATUS `00000740` is explained by the layout the loader and Linux's `tegra_wdt.c` share: count 116 (`0x74`), inactive, no expiry; the counter kept its value after DISABLE, from one run; the earlier note that bits 6, 8, 9 and 10 were unknown was wrong and is removed. `t4a1_screen.py` records `stop_count` and refuses a stop count above the interval's last count (8 tests pass). No model change: the QEMU model checks only `enabled` after the stop, and the screen driver's zero is its own simplification. `ERISTA_WDT_EXPIRY_DESIGN.md`: steps C1 (T4-A1 with CONFIG `0x8785`, stopped after 0.5 s), C2 (wait for the expiry, record the landing place) and C3 (a hang the timer must break), each with its risk, recovery and pass condition; the 120 s reset time is arithmetic, not observed. `ERISTA_T3_B_PREP.md` lists what is built and the proposed device order (T3-R reads only, a temperature loop, then T3 after the WDT answer, then curve control). Nothing is approved: the T3 HOLD stands, no WDT forced reset, no XNU. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (the three new BUILD targets are unbuilt).

Step B and C host work, second round (owner request 2026-12-04 12:43 JST; host tests only, no device operation, nothing approved). (1) Temperature loop: `boot/diag/t2/t2_loop.c` runs T2's real sequence and feeds `SwitchFanControl.h`; 9 tests over T2's model and a scripted bus (steady curve, open diode, no finish, no acknowledge, wrong ID, drop glitch, rise to the limit, failures after the first bytes, sensor out of shutdown), 4 of 5 hand mutants killed, the fifth equivalent. `SwitchFanControl.h` gained `switch_fan_control_fail` (11 tests, a saturation mutant killed). (2) Allowlist audit: the union against T2's and T3's own allowlists over about 260 thousand values per register (3 tests; mutants killed); a source test that raw device pointers exist only in `diag.c` and the `*_access.c` files and that the T2 and T3 gates ask the allowlist first (4 tests, two mutants killed). Object-level audit of a real image stays the Mac's. (3) C1: `tools/package/t4a2_patch.py` (CONFIG `0x8785`, the guard, two texts; T4-A1's files untouched) and `t4a2_patch_test.py` (8 tests: clean pass by `t4a1_screen.py --c1`, armed under 5 s and 100 s or more before the model's reset, a failed stop halts with HOLD POWER and the timer still far from its reset, flat count ends stopped, the allowlist takes `0x8785` and no other word; 4 mutants, one weakened-assert mutant killed by a text test). The screen driver has a model reset clock (`meta` mode). Not done: the build rule, the Mac audit of a C1 image, the `diag_images` check that T4-A1's hash is unchanged, the WDT model scenario (QEMU source absent here). (4) T3-R: it was run on 2026-11-27 (`ERISTA_T3R_RESULT.md`); the earlier line that it still needed approval was wrong. Its measured values are the ones T3's state check wants; a rerun would add only the two CAR words and `PMC_PWR_DET_VAL` (a mismatch there stops T3 with `0A05` before any write). No second run is needed. (5) `ERISTA_WDT_EXPIRY_DESIGN.md`: steps C1, C2 (fallback after a cap, so a missing reset is a finding), C2b (CPU parked), T3-W (watchdog armed around the rail-on window), the dependencies, and why C3 is not a deliberate bus hang (safer evidence first; a hang only if the owner asks after C2 and C2b). The T3 HOLD, no WDT write, no XNU, no SD card write stand. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (six new BUILD targets are unbuilt).

C1 image and T2-L, host work (owner request 2026-12-04 13:10 JST; host tests only, no device operation, nothing approved). C1: `diag_t4a2` (T4-A1 with CONFIG `0x8785`) builds from a patched copy of `boot/` (`diag_images.py --only diag_t4a2`), hash `0e626a05…106f78` (Linux, clang 18.1.3), T4-A1 inspection passes, its audit equals T4-A1's, and the 14 recorded hashes are unchanged (`diag_t4a2_test`, 6 tests). The verified T4-A1 package was not rebuilt. T2-L: `boot/diag/loader/t2l.c` runs T2's prelude once and a fixed number of temperature passes through `SwitchFanControl`, and the new image `diag_t2l` (`//boot:diag_t2l`, entry `iOS Diag T2L`, `t2l_report.c`) shows the limits it used, the first, last and highest reading, the highest duty the curve would ask, and the stop code. It writes no fan register: the register table and allowlist are T2's own, the audit's register accesses equal T2's, and no fan or rail address is formed. Hash `9d832cde…033158` (Linux, with placeholder limits that are not the owner's; the build refuses to compile without them). `diag_t2l_test` (7 tests), `t2l_test` (7), `t2l_report_test` (4), `derived_check.py` with its test, and `ERISTA_C1_MAC_CHECK.md` for the Mac. Correction to the previous report: the hand mutant that removes `mc > highest` is not equivalent (two tests kill it, including a 30, 35, 32, 40 C run that must end at 40 C); only the `taken == 1` half is equivalent. No device operation is approved: the T3 HOLD stands, no SD placement, no WDT write, no XNU. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (the C1 Bazel rule does not exist; the T2-L targets are unbuilt).

Mac result for 69c37ca14 (owner, 2026-12-04 13:27 JST; recorded here). `derived_check.py` on Homebrew clang 23.1.7: diag_t4a1, diag_t4a2, diag_t2 and diag_t2l all `inspection and audit passed`; `diag_t4a2: register accesses equal diag_t4a1`, `diag_t2l: register accesses equal diag_t2`, `diag_t4a2: whole audit equal diag_t4a1`. Bazel: `Executed 4 out of 4 tests: 4 tests pass` (`t2l_test`, `t2l_report_test`, `diag_t2l_test`, `derived_check_test`). Hashes in `boot/diag/erista-derived-mac-hashes.txt` (Mac clang only). The `//boot:diag_t2l` object audit (step 3 of `ERISTA_C1_MAC_CHECK.md`) was not reported. Nothing about a device run follows from this.

C1 package, T2-L preparation and the C2 heat rule (owner request 2026-12-04 13:27 JST; host tests only, no device operation, nothing approved; the T4-A1 package was not rebuilt or touched). Device order is T2-L, C1, C2. (1) T2-L: `ERISTA_T2L_PREP.md` lists the evidence for the limits, three candidate sets (10 s, 60 s, 150 s), the abort conditions and what the approval has to cover (N one-shot writes instead of T2's one). The loop gained a time cap (`0C03`), the screen gained the plan, elapsed time and longest pass, and all parameters now live in `boot/diag/t2l_params.bzl`, checked by `t2l_params.py` (relations only, the numbers are the owner's; the file is a placeholder until the status is `OWNER_SET`). `t2l_screen.py` judges a transcribed screen against those parameters, with a driver that draws the real report lines (7 tests; six judge mutants killed). Placeholder hash `c663abf9…bad0` (Linux). (2) C1: `//boot:diag_t4a2` with `//boot:diag_t4a2_sources` (the patch step), `diag_t4a2_package_test` (10 tests: the target equals T4-A1's with four labels changed, no original file is used where the header is seen, the copy step patches three files and copies seven, and on Linux objects the package check says IDENTICAL and the audit equals T4-A1's); ini, `bl31.bin` and `script.txt` hashes in `erista-t4a2-package-hashes.txt`; the Mac still records `bl33.bin` and the loader. (3) C2: the wait is the loader's event-stream `wfe` wait, not a TMRUS poll; `wdt_wait_budget.py` projects the heat of the wait from a T2-L record (limit, margin and ratio are the owner's); the abort table and recovery are in `ERISTA_WDT_EXPIRY_DESIGN.md`. A bug in my previous commit is fixed here: `erista_package_test` failed because BUILD loaded a constant that the test stubs as a function (now `T2L_DEFINES`, and the stub knows `genrule`). Not verified here: kernel builds, Mac hashes of the new targets, emulator runs, Bazel.

C1 passed its Mac checks at `065a9c47f` (build, audit, package check, 5 Bazel tests; hashes in `boot/diag/erista-t4a2-package-hashes-mac.txt`). T2-L holds candidate A with status PLACEHOLDER and waits for `OWNER_SET` and a written run approval. Next on the host: C2 (WDT expiry wait) and the D-phase list. Not verified here: kernel builds, Mac hashes of the new targets, emulator runs, Bazel.

C2 (`//boot:diag_t4a3`) is implemented and host tested, unrun and unapproved; C2b is merged into it. T3-W has its policy functions only. `ERISTA_VM_DONE_PATH.md` is the short path to the first VM done. Not verified here: kernel builds, Mac hashes of the new targets, emulator runs, Bazel.

XNU package verified on the Mac at `7dc1150ab` (`xnu_mac_all.sh`). `ERISTA_DEVICE_RUNS.md` collects what T2-L, C1 and C2 need before a run. T3-W has its hooks, waiting on C2's `reset_seen`. Not verified here: kernel builds, Bazel, emulator runs.

T2-L ran clean on the Erista (candidate A, 10 of 10, code 0000) and the C2 heat budget passed (projected 31.164 C against 50 C), so candidate B is dropped. Next device step: C1, on its own approval.

C1 ran on the Erista and returned RESULT PASS (owner 2026-12-04 19:37 JST): the reset-enabled WDT0 started, counted and stopped as planned; the screen's T4-A1 header and footer text is stale and recorded as a display defect. Next device step: C2, on its own approval.

C2 ran once on the Erista (owner 2026-12-05): dark at about 40 s, no return, recovered by hand; consistent with a WDT0 reset, cause not read. `reset_seen` stays 0 and T3-W was built on that basis (HOLD_POWER for an unconfirmed rail). Remaining before the first VM done run is the owner's list in `ERISTA_VM_DONE_PATH.md`.
