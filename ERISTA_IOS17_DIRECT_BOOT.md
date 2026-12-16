# Erista: iOS 17 direct boot

Goal: the lock screen on the Erista. Nothing here has run on a device, and no kernel was built where this was written.

## Target and gate

`//boot:erista_ios17_boot` boots the Erista row under the first XNU package's conditions except the stop: trace kernel, one core, features 0 in the header, debug profile. It has its own flag, `--//boot:erista_ios17_boot_run` (default off), so the first XNU flag cannot build it. Without the flag the board table keeps the Erista at boot 0.

`board_header.py derive` takes `--full-run` or `--stop-after-vm`, never both, never neither. Only targets in `_FULL_RUN_TARGETS` may be full runs. The target bakes `switch-no-sd-uhs=1` into the boot-args and no stop word.

Not approved: building with the flag on, writing a card, running.

## Cooling (A)

`drivers/SwitchPower/SwitchEristaFan.cpp` reads the TMP451 SoC diode and sets the fan duty. It takes no part of the OLED's `SwitchThermal`: no CPU rail, DFLL, ALERT or SOC_THERM. Decisions and limits live in `kits/SwitchFan` (`SwitchFan.h`, `SwitchFanControl.h`, the new `SwitchEristaFan.h`) and run on the host.

- Feature: `SWITCH_FEATURE_ERISTA_FAN` (bit 19) is a kernel bit of the Erista row (`SwitchBoardKernel.h`), outside the header mask, so the Erista row stays `0` in `SwitchBoard.h` and the diagnostic images do not change. It takes effect only when the Erista kernel boots, which needs boot 1.
- Start: the board thread, which `switch_root_boot_prepare` starts right after the SD block device is published. On the Erista no other driver of that thread runs, so this is its first entry. It needs IOKit and the interrupt controller for the I2C reads. The log line gives the uptime it ran at. Before that, nothing watches the temperature and the fan is as hekate left it. How long that window is on the console is not measured.
- Rail: a plan from reads writes only what differs from the T3-R state (PWM block clocked and out of reset, `PWM_CSR_1` 0, `LCD_GPIO2` 0x74, `USB_VBUS_EN0` 0x101). It never touches the PWM clock or reset, because a reset pulse clears `PWM_CSR_0`, which holds the backlight. Every access goes through the list in `SwitchEristaFan.h`; the host test runs the plan against all 4096 start states.
- Duty: the top step (102) before the first I2C access, then the curve of `SwitchFan.h`. The duty never goes under 51, so a hung kernel leaves a running fan. The rail is never switched off.
- Sensor: one write, configuration 0x80, only if hekate left it in shutdown. Offsets and rate stay as found.
- Failure: a failed, busy, open or extended range read keeps the top step. Three bad reads in a row, or a reading at the stop limit, set the top step and panic with the cause.
- Limits: stop at 50 C and a stale window of 3 s are the owner's (13:29 JST). The 1 s period, the 15 C glitch drop, three bad reads and the 30 s start cap are proposals. The curve's top step starts at 52 C, so under a 50 C stop it only serves failures. Nothing measured an iOS run's temperature; a warm start may reach 50 C during boot, and that ends the run by panic.
- Start cap: a thread call armed first in `switch_root_boot_prepare` panics 30 s later if the service has not set its first duty. The SD publish that follows counts against it.
- Unmeasured on the Erista: that the fan turns (T3's and T3-W's results are not reported), that `tegra_i2c_init(1)` takes the bus over from hekate cleanly, the TMP451 offsets hekate left.

## Storage (B)

- The SD driver skips the UHS step on the Erista by HIDREV already; `switch-no-sd-uhs=1` is a second guard, so no MAX77620 LDO2 write can happen.
- Loader rows 16 and 18 of `ERISTA_NATIVE_PORT_PLAN.md` (SD reference, SD engine idle) are not measured on the Erista. A refusal there is a loader stop code before the kernel starts.
- The container (root, Data with the overlay and bootstrap) is the install image's: `bazel run //:image_to_card -- diskN --direct --yes` from the Mac writes it to the iOS partition and, as a side effect, the OLED boot files to `switchroot/ios/`. Order on the card: the container first, then `card_xnu.sh` with this package, which stashes the OLED files it replaces and can restore them. The container write is destructive to that partition; which partition is the owner's decision.
- `card_xnu.sh` takes `EXTRA_FILES` for files that must be new on the card, for the installer route (`bootloader/payloads/install-ios.bin`). They are never overwritten.

## XNU after VM done (C)

Read from `kernel/xnu-10063.141.1`, nothing run:

- Platform STARTUP entries outside `osfmk/kern` and `bsd` are six: `lck_init_pv`, `io_map_init`, `cpu_data_startup_init`, `ml_init_lock_timeout`, `PE_init_kprintf_config`, `PE_init_kprintf`. None reads a device register. The macro-generated entries come from headers for locks, zones, sysctls, counters and kalloc heaps, all software state.
- `ml_init_timebase` is never reached (no interrupt controller or timer node in the Erista ADT). Its handlers are read only behind null checks (`machine_routines.c:2174`, `:2302`), and `cpu_get_fiq_handler` has no other reader, so a null set is the same as registering empty ones. The emulator reaches SpringBoard with the same ADT.
- The GPU is off by feature, but `SwitchAccelStub` published only on the boot-arg `switch-no-gpu`. Without it QuartzCore polls `IOAcceleratorES` for 30 s. The stub now publishes when the board lacks `SWITCH_FEATURE_GPU` too, so the Erista needs no word (the log line keeps its format).

## Boot progress after VM done

The first real run (`ERISTA_DEVICE_RUNS.md`) ended on the VM-done text with no further change, so the screen cannot tell a hang from a kernel that draws nothing. Debug kernels in a trace build now mark 24 points on the same framebuffer, in the order the source runs them. Each is a 16 by 16 cell in the row at y 320, under the early stages' row at y 280, at x `16 + 40 * point`.

- Outline is not reached yet, green is reached, red is a step that failed.
- The line at y 344 names the last point. The line at y 368 holds a step counter in hex and the last step as text: every `kernel_bootstrap` log line, `bsd_init`, the launchd attempt, and the name of the board driver being started.
- Every point mark redraws the whole row and the first line, so a console that paints over part of the screen cannot leave a stale cell. A step note redraws only the step line.
- The points, in order: VM done, `serial_init`, kprintf, `PE_init_printf`, `PE_init_platform` enter and return, `machine_startup`, `kernel_bootstrap`, `kernel_bootstrap_thread`, `PE_init_iokit` enter and return, `bsd_init`, APFS kext loaded, IOBSD published, `switch_root_boot_prepare`, SD publish start and done, board driver thread, fan service start, cooling on (top step written), first accepted TMP451 reading, `vfs_mountroot` begin, root mounted, launchd exec.
- Fan service start, cooling on and the first TMP451 reading are three cells. Cooling on is marked only when the duty reads back as the top step; the reading is marked only when the sensor's bytes were accepted by the fan control, not when a read merely returned.
- The first outlined cell after the green ones is the next point the run did not reach. The step line changes only when a new step starts, so a frozen screen says the run is inside the last step or has stopped there; it does not separate a hang from a long wait.

What it cannot show: a hang inside the drawing, a panic before `arm_vm_init` returned (the early screens cover that), and anything the console overpaints after the last mark. A run that has the VM-done stop does not draw the row, so the emulator's VM-done frame is unchanged. The row is drawn only in a debug kernel with the early trace; a release kernel has none of it.

## Userspace status strip

The second real run (`ERISTA_DEVICE_RUNS.md`) got through the kernel and into launchd, so the strip below follows userspace. Debug kernels in a trace build only; a release kernel contains none of it. It is a read-only observer: it takes the locks SwitchProc takes and changes nothing that runs.

Every 2 s of uptime, from launchd's exec, a thread call looks at launchd, backboardd, SpringBoard, datamigrator, migrationpluginwrapper, locationd and lsd and writes seven lines of 16 rows each:

1. `UP` seconds, `TICK` (the scheduler's maintenance ticks, in hex), `SOC` and `MAX` in degrees, `PWM` (the fan duty), `READ n S AGO` (time since the last accepted TMP451 reading, `STALE` after 3 s), `BOOT COMPLETE` or `BOOT NOT COMPLETE`.
2. Lines 2 to 4: `NAME PID Tn Rn Wn Cn`. `T` is the thread count, `R` the threads running or runnable, `W` the threads blocked in a wait that is not a run loop's idle, `C` the CPU milliseconds since the look before. A process that is not running reads `NONE`. A process with `R0` and a frozen `C` is waiting.
3. Line 5, the display: `DISP DRIVER` or `DISP LOADER FB` (who scans the screen), `OVL n` (frames the strip was laid over), then what the driver counted since boot, read from its own members and no register: `SWZ` CPU frames through `swizzle`, `SW` swaps, `PR` presents, `DI` direct scans, `GC` GPU copies, `BY` byte copies, `UF` underflows, `RJ` rejected swaps, `RF` strip copies the driver refused, `FE` frame ends, then `HW`, `ROT`, `DBL`, `DIR` for the paths the driver has armed. Counts are cumulative, so a count that grows after the strip left the screen shows the driver still presenting.
4. Line 6: `OTHER pid name` for every process the table does not follow, so a backboardd that ran under another name, or something new, shows up.
5. Line 7: `CRASH n LAST name`, `EXIT n LAST name pid Xcode` or `Ssignal` (every process exit, not only crashes), `PREV` and `N` (the durable mark the last boot left and its count, when one was read), then `EVENT` with the last step the kernel named (`ORIGINAL PID1 EL0 SYSCALL OBSERVED` was the last one of the second and third runs).

The strip has three pages of seven lines, each shown for three looks (6 s) in turn; the first line ends in `P1/3`, `P2/3` or `P3/3`.

- Page 2, the crash ledger. Line 1: `CRASH`, `EXIT`, `NAMES` (distinct process names seen exiting, of 16 the table keeps; `UNLISTED E n C n` for what did not fit) and `SLIDE` (the shared cache slide of the last crash with registers: a `PC` or `LR` inside the cache minus `SLIDE` is the address `ipsw dyld a2s` takes). Lines 2 to 4: each name as `NAME En Cn Sx` or `Xn`: exits, crashes, and how its last exit ended (signal or exit code), the most crashes first. `FIRST`: the first crash with the time, name, pid, signal `S`, exception `E`, code `C`, then `PC`, `LR`, `ESR` and `FAR` of the faulting thread (pointer authentication bits are cleared from `PC` and `LR`; `NO REGISTERS` when the exit was not on the faulting thread). `TOP xN NAMES k`: the fault most crashes share (same signal, exception and `PC`), how many times and how many different names crashed that way, with the first name that did. `LAST`: the last crash.
- Page 3: backboardd and SpringBoard, each with `PID n` or `NOT RUNNING`, its exits and crashes, and its last two ends. A crash shows the same fault fields, a plain exit `Xcode` or `Ssignal`.

Counts and faults come from the exit hook and the crash hook that already existed. The ledger is debug only, one spin lock held to copy a few hundred bytes, no change to what exits or how.

Reading it when the screen changes:

- The strip is gone from the screen: that shows the display path changed, not that the kernel stopped. A stop is shown by the traces below, or by `UP` and `TICK` standing still on a strip that is still on screen.
- The strip is gone but `DISP DRIVER` was shown with `SWZ` and `OVL` both growing: the overlay ran. The loss is in the driver's path after that.
- `DISP DRIVER` with `SWZ` flat while `PR`, `DI` or `GC` grow: frames reach the screen by a path that does not carry the strip. Only `swizzle` does.
- `RF` grows: the strip copy was refused (the surface was not the 720x1280 block-linear layout it expects).
- `DISP LOADER FB` at the last readable frame: the driver had not shown a frame yet.

A kernel stop leaves three traces that do not need the display: no `SwitchStatus:` lines in the log after the last look (every 30 s while the system runs), the power trail and pstore if the panic path or a warm reset ran, and the durable mark, which survives a held POWER button. The durable mark of this strip is built but off (`STATUS_MARKS` in `kernel/switch/diag/status.c`), because it adds RTC writes on the I2C bus the power marks use. It needs the owner's written approval. With it on, the stage written is `0x70` plus 1 for SpringBoard, 2 for backboardd, 4 for the display driver owning the scanout and 8 for it having shown a frame, rewritten when the stage changes and about every 30 s until System Boot Complete; the next boot's last line shows it as `PREV`.

Why the earlier text vanished: the first frame the display driver shows switches window A to the driver's own block-linear surface, and the loader framebuffer the marks are drawn on is no longer scanned. This comes from the driver source; no run has measured it. The third run showed the strip leaving between 40 and 60 s, which fits, and left the cause open: the strip is carried only by CPU frames through `swizzle`, and the driver has other ways to build a frame. The strip is drawn on the loader framebuffer as before and also kept in a 112 column band (panel columns 592 to 703, the bottom of the landscape view). The driver copies the band over those columns of every frame it builds in `swizzle`, so a frame still carries the strip and nothing else of the frame changes. Text reads in the landscape orientation of the loader's text, so the GUI beside it looks sideways.

- The strip leaves the GUI 20 s after System Boot Complete. Boot-arg `switch-no-diag-overlay=1` removes it from the driver's frames from the first exec (it stays on the loader framebuffer).
- The band is rewritten while the driver may copy it, so a frame can carry half of an update for one refresh.
- The strip hides 112 pixel columns of the GUI. The GPU copy and direct scan paths do not carry it.
- It follows names as the kernel has them: a name cut to 16 characters matches an alias that starts with it. Another binary with the same first 16 characters would be counted as it.
- The display counts are read without a lock, so a window closing under the read can make one count off by that window.

Not changed on purpose: no service is disabled, no wait is skipped, no reply is faked.

After direct scan the strip is no longer on screen. `ERISTA_STATUS_FILE.md` describes the file a debug kernel can keep the same pages in instead (off unless built with its own flag).

## Retrieving what a run logged

Nothing new writes to the SD card or to any block device. The existing channels, in the order to try them:

1. A run that panics, warm resets and returns to hekate leaves `SD:/L4T_panic.txt` and `.bin` (hekate saves the pstore region). The next boot writes `/private/var/Switch/panic-<UTC>.log`. The debug freeze heartbeat turns a hang into this panic once watchdogd has connected.
2. A debug kernel that keeps running logs the strip's three pages about every 30 s (`SwitchStatus:`) next to `SwitchProc`, `SwitchStall`, `SwitchCrash`, `SwitchCPU` and `SwitchSched`. `idevicesyslog` reads them over USB while the system runs.
3. The power trail keeps 255 lines of text in the same RAM region across a warm reset, and the durable mark in the MAX77620's RTC survives a held POWER button. Both are logged at the next boot.
4. With the card in the Mac, `tools/package/read_run_logs.sh list` shows the external disks and `read diskNsM OUT_DIR --card diskN` mounts the card's Data volume read only and copies `Switch/`, `log/`, `Logs/`, the crash reports (`*.ips`), `db/diagnostics` (the unified log) and `db/uuidtext` to a folder on the Mac, then unmounts. `inventory diskNsM --card diskN --role Data|Preboot` lists Launch Services files (`*.csstore`) or `.boot-prefetch` and the cryptex images with size, inode and mtime, copying nothing. `diskNsM` is the APFS volume and `diskN` the card's whole disk (for example `disk15s2` and `disk14`). The volume is found by those identifiers only, never by name or UUID, because a disk image on the Mac can carry the same ones. From `diskutil info -plist` it requires `FilesystemType` apfs (Case-sensitive APFS and APFS both pass), `Internal` false and `RemovableMedia` true for the volume, its physical store and the disk, one physical store on the `--card` disk, no disk image and no snapshot, and the Data role in `diskutil apfs list`. After the mount it reads the plist again and stops unless `WritableVolume` is false. It unmounts on every exit, and a volume that will not unmount makes the run fail with the command to unmount it. It also refuses an `OUT_DIR` inside the volume. The host test runs it against a fake `diskutil`; the macOS read, whether the files exist and whether Data Protection leaves them readable are not tried yet.

A held POWER button loses DRAM, so what only lives in RAM (the trail, the pstore) is lost with it. A WDT reset has landed dark without hekate returning (C2); nothing here assumes it returns.

## Limits of the fan protection on the first real run

Adopted by the owner (13:33 JST): stop 50 C, period 1 s, stale 3 s, three bad reads, glitch drop 15 C, start cap 30 s (provisional). Recorded as constraints of the run:

- Before `switch_root_boot_prepare` nothing is monitored and nothing times the run. That span is the kernel's early start (loader, `arm_init`, `bsd_init` up to that call). It is not measured.
- The start cap is a thread call. In a complete kernel hang, or with interrupts masked everywhere, it does not fire, and neither does the fan service's timer. The last PWM word then stays in the block. The duty floor (51) is the only protection in that case, and it assumes the fan has been started.
- If the fan service never starts, the cap's panic is the only thing that ends the run, and it needs a working timer.
- No CPU throttling exists on this board in this configuration.

## Recovery (D)

- The panic path arms WDT0 with TMR5 only at panic. The debug heartbeat uses WDT4 with TMR6, armed when watchdogd first connects, and refuses to arm unless the block reads idle. The diagnostic images' T3-W timer uses TMR5 and TMR7 and stops itself. No two of them share a register.
- The Erista `bpmpfw.bin` scan (`ERISTA_BPMPFW.md`) resolves accesses to CAR, I2C5 and PMC only, so the BPMP firmware does not appear to touch WDT4. A static scan, not a proof.
- A WDT reset lands dark (C2). Nothing here assumes the reset stops the fan or that hekate comes back; that is why the duty floor exists. The heartbeat stays armed.

## Card and build scripts

`ERISTA_IOS17_CARD.md` has the layout and order. `card_ios17.sh` is `card_xnu.sh` with its own approval word (`ios-ios17-boot`), record and stash, so the first XNU approval cannot open it. `update-check` and `update` put a later package on a card that already ran, rewriting only changed FAT files and keeping the stash, the old record and the container (`ERISTA_IOS17_CARD.md`). `ios17_boot_build.sh --approved ios-ios17-build` is the only script that builds with the flag on; it ends by recording the card hashes and writes no card.

## Mac check (E)

`tools/package/ios17_mac_all.sh`: the kernel and both new drivers, the package with the flag off (loader margin, slot, boot-args words), the two builds that must fail, aquery-only gate checks (flag on shows `--full-run`, the first XNU flag does not open it), and the tests.
