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
| F6 | Time limits | Calibration 10 ms by CNTPCT, bounded by 5,000,000 reads, before any write (CNTPCT stuck: refused with nothing written). Wait: 0.5 s of TMRUS, 2 s CNTPCT deadline, read cap from the calibration, backwards TMRUS refused. Armed limit 5 s, checked after every drawn line and not inside the wait. Armed time in the worst case: the wait's 2 s plus four drawn lines of about 0.1 s each, near 2.4 s. A hang is outside all of it. All values provisional and not a safety guarantee. |
| F7 | Every abnormal path stops the timer | Yes for every stop code returned by the run: the stop sequence runs whenever any write was sent, after any code, including NOT_SHOWN and ARMED_TIME. F1 is covered by the exception hook. Not covered: a hung access, and the person holding POWER mid run. |
| F8 | Screen failure | A line that is not drawn and settled stops the run (`NOT_SHOWN`). Before the first write nothing is sent. After a write the stop sequence still runs. With no screen at all (`diag.screen` false) the first line fails and nothing is touched, with nothing on screen to say so. The last line's failure is ignored. |
| F9 | STOP_FAILED | Red line, halt, no reset, no dwell. The timer may still count; its first expiry is at most 30 s after START and has no action enabled. The person holds POWER. The stop was tried three times first (F2). |
| F10 | Return to hekate | After a run with any stop code except STOP_FAILED, the loader prints the result, waits 15 s and calls PSCI SYSTEM_RESET, the path that returned to hekate in nine earlier runs. It needs EL1, a CNTFRQ of 19.2 MHz and an advancing counter, otherwise it halts. Whether the reset leaves a stopped timer 5 as it was is not shown; a second run is refused at the precheck if it did not. |
| F11 | Precheck strictness | STATUS must read 0, as T4-R read it. A nonzero but harmless STATUS would refuse the run with nothing written, which is the safe direction. |

## Before a run, in order

1. Mac verification of the F1, F2 and F3 fixes (commands in the commit report).
2. Linux survey below, results reviewed.
3. Written approval for a real run, a card procedure like T3's, a POWER hold plan. T3's HOLD does not change.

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

## T4-A1 source files

Image logic, `boot/diag/loader/`: `t4a1.h`, `t4a1.c`, `t4a1_regs.c`, `t4a1_gate.c`, `t4a1_access.c`, `t4a1_time.c`, `t4a1_settle.c`, `t4a1_report.h`, `t4a1_report.c`. Integration: `boot/diag/loader/diag.c` (`report_t4a1`, `show_t4a1`, the unconfirmed stop halt at the end of `switch_diag_after_transition`, the exception hook in `probe_show_exception`), `boot/diag/loader/exit.c`, `boot/handoff/entry.S`, `boot/BUILD.bazel` (`diag_t4a1`), `boot/diag/loader.bzl`.

Build and inspection, `tools/package/`: `diag_images.py`, `diag_loader.py`, `diag_loader_inspect.py`, `diag_mmio_audit.py`. Tests: `boot/diag/loader/test/t4a1_test.cpp` and its `BUILD.bazel`, `tools/package/test/diag_t4a1_test.py`, `diag_t4a1_mutation_test.py`, `diag_loader_test.py` (flag path). Records: `boot/diag/erista-diag-image-hashes.txt`, `boot/diag/erista-t4a1-mmio-audit.txt`, `ERISTA_T4A1_DESIGN.md`, `ERISTA_T4A1_RUN.md`, this file. Model: `tools/t4a0/`.
