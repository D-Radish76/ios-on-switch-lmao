# T4-A1 pre-run review

Review of `8faf0ae58`. F1, F2, F3 and the STATUS, deadline and draw findings below were fixed offline afterwards (status column). The image is not approved to run, is on no card, and `boot` stays 0.

Mac record of `8faf0ae58` (owner, 2026-11-29 17:17 JST): before the fix Bazel regression 7 of 7 PASS; after it `bazel build --config=ios17 //boot:diag_t4a1` succeeds, the added regression tests pass 3 of 3, `AUDIT PASSED (T4-A1)` with audit exit 0, `diag_images` inspection exit 0, the 13 hashes identical before and after the fix, diff exit 0.

## Findings

| # | Item | Result |
| --- | --- | --- |
| F1 | Exception while armed | **Fixed offline.** `probe_show_exception` used to end in `switch_diag_exit`, a 15 s wait and a PSCI reset, with the timer still armed. Now it calls `switch_t4a1_exception_stop` first, before anything is drawn: up to three stop attempts, then continue only if the stop is confirmed. An unconfirmed stop, or an exception inside the loader's own stop, draws STOP NOT CONFIRMED and halts with no reset. A second exception while the handler stops halts at once without drawing. The hook does not make a hung bus access return, so it gives no recovery from an MMIO hang. Not run on a device. |
| F2 | STOP_FAILED has no retry | **Fixed offline.** The stop sequence runs up to three times (two resends) and stops after the first attempt whose PTV and STATUS read idle. STOP_FAILED needs all three to fail. |
| F3 | START sent twice | Fixed offline with a run time guard: `switch_t4a1_arm_refused` refuses any arming write whose `issued` bit is set, and any arming write while the stop runs. The single call site and the precheck stay. |
| F4 | Bits 12 to 15 | Held at four points: the allowlist has one CONFIG value, a compile time assertion checks it, PTV and CONFIG are read back after their writes, and both are read again after START. The stop writes touch UNLOCK, COMMAND and PTV only. Not held: whether a block with those bits clear can still reset the console. That is unknown. |
| F5 | Allowlist against every access | Every device load and store is in `switch_t4a1_read32` and `switch_t4a1_write32`, called only by `switch_t4a1_access`, which asks the allowlist first. The image holds the seven register words once each (audit and Mac audit). The logic layer asks the allowlist too, so a refusal is a stop code and not a silent zero. |
| F6 | Time limits | Current implementation. Calibration: 10 ms of CNTPCT, bounded by 200,000 reads, before any write (a CNTPCT that does not advance is refused with nothing written); the clocks must agree within 50 permille. Wait: 0.5 s of TMRUS with a 2 s CNTPCT deadline checked first after every read, then the armed limit, then a backwards TMRUS, with a read cap equal to the reads that fit in 2 s in the calibration. Armed limit 5 s, judged after every drawn line and after every read inside the wait. Armed time in the worst case: the wait's 2 s plus the lines drawn while armed (about 0.1 s each), near 2.4 s. A hang is outside all of it. All values are estimates from one read only run and not a safety guarantee. |
| F7 | Every abnormal path stops the timer | Yes for every stop code returned by the run: the stop sequence runs whenever any write was sent, after any code, including NOT_SHOWN and ARMED_TIME. F1 is covered by the exception hook. Not covered: a hung access, and the person holding POWER mid run. |
| F8 | Screen failure | A line that is not drawn and settled sets `NOT_SHOWN`, and no later step begins. Before the first write nothing is sent. After a write the stop sequence still runs, including when the failed line is the one announcing the stop. With no screen at all (`diag.screen` false) the first line fails and nothing is touched, with nothing on screen to say so. A failure on the last line sets `NOT_SHOWN` after the stop, so that run does not pass. |
| F9 | STOP_FAILED | Red line, halt, no reset, no dwell. The timer may still count; its first expiry is at most 30 s after START and has no action enabled. The person holds POWER. The stop was tried three times first (F2). |
| F10 | Return to hekate | After a run with any stop code except STOP_FAILED, the loader prints the result, waits 15 s and calls PSCI SYSTEM_RESET, the path that returned to hekate in nine earlier runs. It needs EL1, a CNTFRQ of 19.2 MHz and an advancing counter, otherwise it halts. Whether the reset leaves a stopped timer 5 as it was is not shown; a second run is refused at the precheck if it did not. |
| F11 | Precheck strictness | STATUS must read 0, as T4-R read it. A nonzero but harmless STATUS would refuse the run with nothing written, which is the safe direction. |

## Before a run, in order

1. Mac verification of the F1, F2 and F3 fixes: done on `8a751e3f2` (`ERISTA_T4A1_RUN.md`).
2. Linux survey below: done, results and kernel cross-check in the next section.
3. Written approval for a real run. The card procedure and the POWER hold plan are written in `ERISTA_T4A1_RUN.md` and not executed. T3's HOLD does not change.
4. The read only pre-diagnostic T4-A1-R: done, PASS on 2026-11-30 (`ERISTA_T4A1R_RUN.md`). Its re-evaluation of the limits and the run decision is the last section of this file.

## Linux survey (read only)

`tools/linux_survey/t4a1_survey.sh [outdir]` collects kernel and device tree facts into `~/t4a1-survey`. It does not open `/dev/mem`, `/dev/watchdog` or any i2c device, does not use sudo, does not write to `/proc` or `/sys`, and does not bind or unbind drivers. `survey_test.py` checks that. `dmesg` and debugfs may need the owner's own root shell; the script skips what it cannot read.

What each part answers:

| Item | Open question it informs |
| --- | --- |
| `/sys/firmware/fdt` copied and decoded | exact `watchdog@60005100` and timer nodes of the running DTB: timer index, expiry count, reg sizes |
| `/proc/iomem` | whether Linux claims `0x60005060` (timer 5) or `0x60005070` (timer 7) and the block at `0x60005100` |
| `/proc/interrupts`, `/sys/class/watchdog` | whether any watchdog or timer driver is bound; the survey must never open a watchdog device |
| dmesg lines for `arch_timer`, watchdog, reset reason | CNTFRQ at Linux (expected 19.2 MHz), last reset line |
| `/proc/config.gz` | which watchdog and timer drivers are built |
| `clk_summary` for timer clocks | the TMRUS source rate |

Also from the network (not on the console): read `drivers/watchdog/tegra_wdt_t21x.c`, the `tegra210` timer driver and the DT bindings in `CTCaer/switch-l4t-kernel-nvidia` and `switch-l4t-kernel-nvidia-linux` for comments or headers that name `WDT_CFG` bits 12 to 15 and say what clearing them does. That is the biggest open item and the most likely to be answered by source.

Excluded this round: any write, `/dev/mem`, `devmem`, i2c tools against the PMIC, loading or unloading modules, opening `/dev/watchdog`.

## Linux survey results and kernel cross-check (2026-11-29)

Console facts from the owner's Switch (Ubuntu 24.04.4, kernel 4.9.140-l4t, aarch64): clocksource `arch_sys_counter`, arch timer 19.2 MHz, `osc` 38.4 MHz, `clk_m` 19.2 MHz, `clk_m_div2` 9.6 MHz, `clk_m_div4` 4.8 MHz, timer clock 19.2 MHz. `/proc/iomem` lists only the PMC block `7000e400-7000e7ff` for the search terms. The live DTB (172160 bytes, 974 nodes) has:

| Node | Content |
| --- | --- |
| `/timer` | `arm,armv8-timer`, `clock-frequency` 19200000, okay |
| `/timer@60005000` | `nvidia,tegra210-timer`, reg `0x60005000` size `0x400`, SPI 176 to 179, okay |
| `/watchdog@60005100` | `nvidia,tegra-wdt-t21x`, reg `0x60005100` size `0x20` and `0x60005088` size 8, `nvidia,timer-index` 7, `nvidia,expiry-count` 4, `timeout-sec` 120, `nvidia,enable-on-init`, status disabled |
| `/i2c@7000d000/max77620@3c/watchdog` | `maxim,wdt-boot-timeout` 16, `maxim,wdt-clear-time` 13, status disabled |

Checked against `CTCaer/switch-l4t-kernel-4.9`, branch `linux-rel32` at `a4dc4f9ff2c9`. The branch name and kernel version match Switchroot's 4.9.140 line; that this is the exact commit of the 5.1.2 image is not known.

**Timer numbers.** `drivers/clocksource/tegra210_timer.c` puts the per CPU event timers at `0x90 + cpu * 8`, so `tegra210_timer0` to `tegra210_timer3` sit at `0x60005090`, `98`, `a0`, `a8` and take SPI 176 to 179 in order. TMR5 at `0x60005060` is `0x30` below the first of them and no CPU timer uses it. The same driver writes the microsecond timer's `USEC_CFG` (`0x14`); TMRUS at `0x10` is not a CPU timer.

**TMR5.** Mainline `drivers/watchdog/tegra_wdt.c` in the same tree uses `WDT_TIMER_BASE 0x60`, `WDT_TIMER_ID 5`. So TMR5 is the stock Linux watchdog timer, and T4-A1 uses the pair that driver uses. Its start writes `PTV = 250000 | EN | PERIODIC`, `CONFIG = 5 | timeout << 4 | bit 15`, then `COMMAND = 1`. Its stop writes unlock `0xc45a`, `COMMAND = 2`, `PTV = 0`. T4-A1 writes the same PTV, the same CONFIG without bit 15, the same START and the same stop. The driver comment says the reset happens on the fourth expiration, and `get_timeleft` reads STS count from bits 11:4 and expiry from bits 13:12, which is how T4-A1 decodes STATUS. NVIDIA's L4T guide says WDT0 uses TIMER7 there and TIMER7 must not be used for anything else ([WDT page](https://docs.nvidia.com/jetson/archives/l4t-archived/l4t-282/Tegra%20Linux%20Driver%20Package%20Development%20Guide/WDT_proc.html)), which is why the precheck reads TMR7 PTV too. This DTB disables the watchdog node, so on this image neither watchdog driver should be running; `/proc/iomem` agrees, but the timer driver maps with `of_iomap` and would not show there either, so that line is weak evidence on its own.

**`0x60005088` against TMR7 `0x60005070`.** The difference is `0x18`, three timer slots of 8 bytes. In `tegra-wdt-legacy.c` the second reg is the watchdog's timer, and the timer source field is derived from its address: for offsets of `0x50` and above, `source = (3 + (offset - 0x50) / 8) % 10`. That gives 5 for `0x60`, 7 for `0x70`, and 0 for `0x88` (the `% 10` wraps 10 to 0). The legacy driver never reads `nvidia,timer-index`, so the property 7 is not what that driver uses, and its address would select source 0. The DTB is therefore internally inconsistent for any driver that follows this tree. The node is disabled, and the legacy driver here matches `nvidia,tegra-wdt`, not `nvidia,tegra-wdt-t21x` (match tables in `Makefile`/`Kconfig` not fetched, so which driver the Ubuntu image actually has is open). None of it touches TMR5, and a node that selected TMR7 or source 0 would make the precheck refuse: it requires WDT0 CONFIG, STATUS and both PTV words to read zero.

**Bits 12 to 15.** The legacy driver names them: bit 12 `INT_EN`, 13 `FIQ_EN`, 14 `SYS_RST_EN`, 15 `PMC2CAR_RST_EN`. That is the same four actions T4-A1's CONFIG leaves clear (`0x785` has none of them). The mainline driver sets only bit 15 and says the reset happens at the fourth expiration. The legacy driver's debugfs `disable_wdt_reset` clears bits 14 and 15 and keeps the timer running, so NVIDIA's own driver has a mode where the counter runs with the reset enables off. It leaves bits 12 and 13 set, though, and it never runs with all four clear. So the source supports naming and layout; it does not state what an expiry does with every enable off, and the TRM is still missing. NVIDIA's L4T page says only that on timeout "the WDT0 hardware sends a reset signal to the CPU".

**TMRUS.** Not a 1 MHz crystal. `tegra210_timer.c` programs `USEC_CFG` from the timer clock: for 19.2 MHz it writes `0x045f`, commented `(95+1)/(4+1)`, meaning the clock is multiplied by 5 and divided by 96, giving 1 MHz. The table also has 38.4 MHz at `0x04bf`. The value is rewritten on resume, so it is state somebody has to set. T4-A1 never writes it; it measures TMRUS against CNTPCT before any write and refuses unless the two agree within a quarter, so a bootloader that leaves it unset ends the run as a clock stop. CNTFRQ at Linux is 19.2 MHz, which is the 19.2 MHz the loader requires.

## Residual risk and run decision (2026-11-29)

Lower than before:

- TMR5 and WDT0 CONFIG, PTV, COMMAND, UNLOCK and STS offsets and bit layout now agree with two NVIDIA driver sources and match the stock Linux watchdog's use of TMR5.
- No CPU timer shares TMR5, and the DTB's watchdog and PMIC watchdog nodes are disabled.
- The four expiry action bits are named, and T4-A1 leaves all four clear; the first expiry is 30 s away and the run ends after about 0.5 s.

Unchanged:

- What an expiry does with bits 12 to 15 clear is not documented anywhere reachable. T4-A1 does not rely on reaching an expiry, but a stop that fails leaves the timer armed.
- The exception stop and the retried stop do not recover a hung MMIO access, and a POWER hold has not been shown to recover one.
- Reading TMRUS, PTV and STS from the diagnostic image's exception level and with hekate's clock state is unmeasured, as are read latency and the 25 percent clock tolerance.
- Whether anything between hekate and this image (BPMP firmware, secure monitor) uses TMR5 or the WDT block is unknown. The precheck would turn that into a stop, not a reset.
- The kernel tree is the CTCaer branch, not proven to be the 5.1.2 build, and the DTB shows the node mismatch above.

Decision: the offline work is finished and the Mac checks pass, but there is still no source that says what an expiry does with all four enables clear, and no rehearsal of the POWER hold. I would not run T4-A1 on the device yet, and nothing here changes the HOLDs: T4-A2 and T4-P, the T3 real run and the XNU real boot stay on hold, `boot` is 0, the feature mask is 0, and T3 and T4 are not waived. A run needs your written approval and a card procedure first.

## T4-A1-R result and re-evaluation (2026-11-30)

The owner ran `diag_t4a1r` once (Mac and card record in `ERISTA_T4A1R_RUN.md`): `BITS 00`, `STOP 0000`, 37236 reads of the five registers, no hang, hekate returned by itself, mean read 2760 ns (2604 to 3489), CNTFRQ 19.2 MHz, deviation 0 permille in the 10, 50 and 200 ms windows, TMR7 PTV, TMR5 PTV, WDT0 CONFIG and STATUS all `00000000` in 8 rounds. Recorded as PASS. It is one boot of one console, and a read only pass.

### Limits against the measurements

37204 timed reads in about 260 ms of windows is about 143 loop passes per ms, or 7 us a pass. T4-A1's own loop differs a little, so read the counts as rough. The figures follow from that rate.

| Limit | Now | Expected from the measurement | Margin | Recommendation |
| --- | --- | --- | --- | --- |
| Calibration read cap | 5,000,000 | about 1,430 for 10 ms | 3,500 times; a CNTPCT that never advances is polled for about 35 s, with nothing written | lower to 200,000 (140 times, about 1.4 s) |
| Wait read cap | 2 times the reads of 2 s, about 573,000 | about 71,000 for the 0.5 s target | 8 times; only a CNTPCT that freezes mid wait reaches it, after about 4 s armed | factor 1 (about 286,000, 4 times the target, about 2 s) |
| Wait target | 0.5 s of TMRUS | needed for one count on two PTV ticks | none to spare | keep |
| Wait deadline | 2 s | 0.5 s | 4 times | keep |
| Armed limit | 5 s | about 1 s: the wait plus about four lines at 0.1 s | 5 times expected, 2 times the 2.4 s worst case | keep |
| Clock tolerance | 250 permille | under 1 permille | at least 250 times | optional 50 permille, still 50 times the measurement |
| Slow read (T4-A1-R only) | 1 ms | 3.5 us worst | 280 times | not used by T4-A1 |

The tolerance needs one more caveat: TMRUS comes from the same 19.2 MHz clock by the `USEC_CFG` ratio, so agreement shows the ratio is right and not that two clocks are independent. Both would move together if that clock changed, and the check could not see it.

None of these recommendations is needed for safety on the measured evidence, and none is implemented. A change means a new image hash, a new Mac pass and a new audit, so it is worth doing only if the owner wants a run on the tighter numbers. With no change, the recorded `diag_t4a1` image stays as it is.

### What the run settled and what it left

Settled, for this boot: the five registers can be read from the diagnostic image at its exception level without a hang; TMR5, TMR7 and the WDT0 block are idle and nothing else touches them over about 1.75 s; the wait loop's cap, deadline and calibration rest on a real rate; TMRUS is 1 MHz.

Left, and not reachable by reading:

- Whether the PTV, CONFIG and START writes are accepted, read back and start the count. Only a write shows it.
- What an expiry does with bits 12 to 15 clear. T4-A1 does not wait for one (30 s period against about 1 s, 2.4 s at worst), but a stop that fails leaves a counting timer.
- Whether a POWER hold ends an armed timer or a hung access. It cannot be rehearsed without arming.
- A write that hangs or faults. The read result says the block is clocked and answers reads, not that it answers writes.

### Run decision

The offline and read side conditions are met, and the reads that T4-A1 depends on behave as designed. That moves T4-A1 from "not ready" to "ready for an owner decision". It does not make it safe, and I do not claim that. The decision is whether to accept the four open items above. If the owner accepts them, the run can follow the conditions below. Without that written acceptance the HOLD stays. T4-A2 and T4-P, the T3 real run and the XNU real boot stay on hold, `boot` is 0, the feature mask is 0, and T3 and T4 are not waived.

Required before a T4-A1 run:

1. The owner's written approval of the run that names the four open items as accepted.
2. The adjusted image of the section below, after the Mac build, regression, audit and a recorded Mac flat hash. The earlier recorded image (Mac flat hash `aad54cb1...`) is superseded.
3. The card procedure of `ERISTA_T4A1_RUN.md`, with the new files hash checked on the card and the stash and restore done as for T4-A1-R.
4. A charged console, the POWER hold plan open, one attempt, and a photograph at each step. Any line that is not PASS, any reset, and any 30 s with no new line ends the session, with no second run until the result is reviewed.
5. Nothing else on the card writes to the console that boot.

### Further diagnostics

None is needed to take the decision, because none can answer what is left:

- Another read only run adds little. It would only show a cold boot or a second console, which the owner can ask for at no cost to risk, but it cannot touch the four open items.
- Reading `USEC_CFG` or other timers adds nothing: TMRUS already agrees with CNTPCT.
- A write test with no arm (a PTV or CONFIG write alone) would test write acceptance, but it is the same exposure as T4-A1's steps 3 and 4, which write before START and stop on a readback mismatch. A separate image would repeat the same risk and add a review cycle for what T4-A1 reports anyway.
- The expiry behaviour and the POWER hold with an armed timer need an expiry or an armed timer. That is T4-A2 and T4-P, or the run itself, and both stay on hold.

## Limit adjustment (2026-11-30, owner approved, offline)

Done as recommended above, nothing else changed: calibration read cap 5,000,000 to 200,000, wait read cap factor 2 to 1, clock tolerance 250 to 50 permille (`SWITCH_T4A1_AGREE_PERMILLE`, the test is `difference * 1000 <= interval * 50`). Kept as they were: 0.5 s target, 2 s deadline, 5 s armed limit, three stop attempts, bits 12 to 15 clear, TMR5 only, the allowlist, the exception stop and the one time START.

Effects, from T4-A1-R's rate of about 7 us a loop pass (about 143 per ms):

- Calibration: about 1,430 reads for 10 ms against a cap of 200,000, 140 times. A CNTPCT that does not advance is polled for about 1.4 s and then refused with nothing written.
- Wait: about 71,000 reads for 0.5 s against a cap of about 286,000, 4 times, and a cap that is about 2 s of reads. If CNTPCT freezes mid wait the cap is the only bound, about 2 s armed instead of about 4 s.
- A read rate after START more than about 4 times faster than in the calibration ends the wait early as WAIT and stops the timer. The host test passes at 3 times faster and stops at 5 times. A slower rate meets the 2 s deadline first.
- Tolerance: a 5 percent difference passes, 5.01 percent stops, in calibration and after START. The measured deviation was under 1 permille, 50 times inside. TMRUS and CNTPCT come from the same 19.2 MHz source, so this does not catch a fault in that source.

These times are estimates from one run on one console. They do not recover a hung MMIO access, and a POWER hold with an armed timer is still unrehearsed. `diag_t4a1` Linux hash is now `90627fb4...`; the thirteen other hashes, including the executed `diag_t4a1r` (`01060d54...`), are unchanged. T4-A1 stays on hold and needs the written approval and conditions above, with the new Mac flat hash recorded first.

## T4-A1 source files

Image logic, `boot/diag/loader/`: `t4a1.h`, `t4a1.c`, `t4a1_regs.c`, `t4a1_gate.c`, `t4a1_access.c`, `t4a1_time.c`, `t4a1_settle.c`, `t4a1_report.h`, `t4a1_report.c`. Integration: `boot/diag/loader/diag.c` (`report_t4a1`, `show_t4a1`, the unconfirmed stop halt at the end of `switch_diag_after_transition`, the exception hook in `probe_show_exception`), `boot/diag/loader/exit.c`, `boot/handoff/entry.S`, `boot/BUILD.bazel` (`diag_t4a1`), `boot/diag/loader.bzl`.

Build and inspection, `tools/package/`: `diag_images.py`, `diag_loader.py`, `diag_loader_inspect.py`, `diag_mmio_audit.py`. Tests: `boot/diag/loader/test/t4a1_test.cpp` and its `BUILD.bazel`, `tools/package/test/diag_t4a1_test.py`, `diag_t4a1_mutation_test.py`, `diag_loader_test.py` (flag path). Records: `boot/diag/erista-diag-image-hashes.txt`, `boot/diag/erista-t4a1-mmio-audit.txt`, `ERISTA_T4A1_DESIGN.md`, `ERISTA_T4A1_RUN.md`, this file. Model: `tools/t4a0/`.
