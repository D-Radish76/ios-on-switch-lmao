# WDT0 forced reset: design of the steps after T4-A1

Design only. No register is touched and nothing here is approved. Each step below needs the owner's written approval with the operation, risk, recovery and pass condition. Erista only.

## What T4-A1 measured, and what it did not

| Measured (one run, 2026-12-04) | Not measured |
| --- | --- |
| The six writes of `ERISTA_T4A1_PREP.md` took: PTV and CONFIG read back as written | any expiry, interrupt or reset |
| STATUS bit 0 set and the count fell 119 to 117 in 0.500007 s: one tick per 0.25 s, as PTV `0xC003D090` (250000 us) says | what the console does with the reset action bit set |
| UNLOCK, DISABLE and PTV 0 stopped it: bit 0 clear, PTV 0 | a POWER hold with an armed timer |
| After the stop STATUS read `00000740` | which registers survive the PSCI reset |

## STATUS `00000740`

The field layout is the one the loader already decodes (`SWITCH_T4A1_STS_*`) and Linux's `tegra_wdt.c` names: bit 0 active, bits 4 to 11 the count, bits 12 and 13 the expiry count. `0x740` is count 116 (`0x74`), inactive, no expiry. The interval ended at 117, so the stop read 116: the counter kept its last value after DISABLE and one more tick landed before the stop. That is what the numbers say; it rests on one run, and Linux's stop path does not say what DISABLE does to the count. The loader's screen driver (`t4a1_screen_driver.c`) returns 0 once disarmed, which is its own simplification and not the model of the console. The QEMU model checks `enabled` after the stop and no STATUS word, so no model change is made.

The judge now records `stop_count` and refuses a stop count above the last count of the interval.

## Timing, derived and not observed

At 4 ticks a second and the loader's period of 120 ticks, one expiry is 30 s. Linux's driver waits for the fourth expiry, so a reset with the action bit would come about 120 s after the start. That is arithmetic from the measured tick and Linux's comment. The first expiry is also the first time the interrupt line would rise.

## Steps

| Step | Operation | New MMIO | Risk | Recovery | Pass |
| --- | --- | --- | --- | --- | --- |
| C1 | T4-A1's six writes with the PMC reset action (CONFIG `0x8785`, bit 15 as Linux sets it), stopped after 0.5 s | one new CONFIG word | the stop fails with the action armed; the console resets at about 120 s | the loader halts with HOLD POWER on a failed stop and the person holds POWER at once (this is also the first rehearsal of a POWER hold with an armed timer, so it is stated before the run) | `CLEAN_PASS` by `t4a1_screen.py --c1`, no reset |
| C2 | the same arm, with a long enough period to photograph the screen first, then wait for the expiry with the CPU polling TMRUS; a fallback releases the timer and returns by PSCI if no reset came by the cap | none beyond C1 | the console lands outside hekate (dark, stock, a loop) | wait one minute; hold POWER 12 s or more (power loss clears the timer block as far as known); RCM with the jig and hekate by injection | the landing place written down, whichever it is; hekate back by RCM |
| C2b | as C2, with the CPU parked after the arm (interrupts masked, `wfi` loop, no device read) | none | as C2 | as C2 | the reset comes with no CPU activity: the expiry does not need the CPU |
| T3-W | T3 itself with WDT0 armed (reset action) around the rail-on window, released by the off sequence | T3's six writes plus C1's six | a rail that stays on if both the off sequence and the reset fail | the reset is the recovery; POWER hold otherwise | T3's pass, and the timer released before the loader ends |

C1 does not approve C2, C2 does not approve C2b, and none of them approves T3-W. A step is designed in detail only after the one before it has a result.

### What C1 is in the sources

`tools/package/t4a2_patch.py` writes patched copies of three T4-A1 files: the CONFIG word (`0x00008785`), the guard in `t4a1_regs.c` (only bit 15 may be set among bits 12 to 15), and two screen texts (`T4A2 START ... RESET BIT SET`, `NEXT: WDT0 CONFIG TO 00008785 ...`). T4-A1's own files are not edited, so its verified package is untouched. A replacement that does not match exactly once stops the script. `t4a2_patch_test.py` builds the patched loader against the model console and shows:

- the normal run is a clean pass of `t4a1_screen.py --c1`, and the timer is idle at the end;
- the longest armed time is under the loader's own 5 s limit, and 100 s or more remain before the model's reset at 120 s (four expiries of 120 ticks of 0.25 s, derived, not observed);
- a stop that does not take halts with HOLD POWER, the timer still armed and no reset yet: the person has the remaining time, at least 100 s of the model's 120 s;
- a count that does not fall ends with the timer stopped;
- the CONFIG allowlist takes `0x8785` and no other word; `0x0785` is refused, so the C1 image cannot arm the way T4-A1 did;
- the T4-A1 judge refuses the C1 screen and the reverse.

Built on Linux (clang 18.1.3, `diag_images.py --only diag_t4a2`, derived from a patched copy of `boot/`): flat SHA-256 `0e626a052bfda859643b955714e086bbed31676e8cb5ea6f902c208226106f78` in `boot/diag/erista-t4a2-image-hash.txt`. It passes the T4-A1 inspection, and its MMIO audit (`erista-t4a2-mmio-audit.txt`) equals T4-A1's after masking addresses. The 14 recorded hashes, T4-A1's included, are unchanged. `diag_t4a2_test.py` covers this. Not built with Bazel, not run anywhere.

### C1 package

`//boot:diag_t4a2` is T4-A1's target with four labels changed (name, entry `ios-diag-t4a2`, ident `iDiagA2`, title `iOS Diag T4A2`) and ten sources taken from `//boot:diag_t4a2_sources`. That genrule runs `t4a2_patch.py --copy` over every file that sees T4-A1's header. Three change, seven are byte for byte T4-A1's, and the step fails if a patch target is missing or a replacement does not match exactly once. `diag_t4a2_package_test` checks all of this, including that the target equals T4-A1's after those substitutions and that no file that sees the header comes from the original directory.

| | T4-A1 | C1 |
| --- | --- | --- |
| WDT0 CONFIG word | `0x00000785` | `0x00008785` (PMC reset action, bit 15) |
| Static assert | no action bit | only bit 15 |
| START line and the NEXT line | `T4A1 START.`, `CONFIG TO 00000785` | `T4A2 START.`, `CONFIG TO 00008785` |
| Entry, ini, ident, title | `ios-diag-t4a1`, `iDiagA1` | `ios-diag-t4a2`, `iDiagA2` |
| `script.txt`, `bl31.bin` | `f762d2a3…`, `dea0ecd4…` | the same bytes |
| `bl33.bin`, `loader.uboot.bin` | the Mac's verified ones | differ (the loader); the Mac records its own |

The package pipeline (`diag_loader.py link` and `build`, `diag_package_check.py`, `diag_mmio_audit.py --uboot-image --t4a1`) ran on Linux objects in the test: the package check says `IDENTICAL` and the audit equals T4-A1's. The compiler-independent files are recorded in `boot/diag/erista-t4a2-package-hashes.txt`. Not built with Bazel, not run anywhere.

Still to do before a request: on the Mac, `bazel build //boot:diag_t4a2`, the object audit, `diag_package_check.py` with the C1 names, and the `bl33.bin` and `loader.uboot.bin` hashes recorded; and the WDT model scenario for `0x8785` released early (the QEMU source is not in this session, so it is not written).

### C2: the wait, the fallback and the heat

The loader must not depend on the reset to end. Plan: period 40 (a reset about 40 s after the arm, derived), the same six writes, then the wait the loader's exit already uses: interrupts masked, the event stream on, `wfe` and a compare of the counter. That is a system register read, not a TMRUS poll, so the CPU is idle between events and C2 reads no device while armed. The same wait ends every diagnostic run (`RESET IN 15 S`), and each one that ran returned to hekate by PSCI (`ERISTA_T2_RESULT.md`, `erista-t4a1-run1.txt`). If the counter shows 55 s without a reset, the loader runs the stop writes, confirms idle and returns by PSCI as every earlier image does: a missing reset is then a finding ("the action bit did not reset the console") and not a hang. The screen before the arm shows the planned reset time and the cap. Nothing in C2 is built.

C2b parks the CPU the same way, so it is the same loop with no screen update during the wait. It keeps the software cap: nothing about the park removes the event stream. The one case neither step bounds in software is a hang before the first `wfe`, which is the POWER hold.

Heat. The fan is off and the display is on for the whole wait, so the wait is bounded by time and by what a T2-L run measured. C2 reads no temperature while armed on purpose: I2C traffic with the reset armed would add a second thing that can hang the step. T2-L comes first, as the order says, and `tools/package/wdt_wait_budget.py` turns its record into a condition for the approval:

```
python3 tools/package/wdt_wait_budget.py --record t2l-record.txt --wait-s W --limit-c L --margin M --min-observation-ratio R
```

`W` is the dwell before the arm plus the cap. The tool projects the run's highest reading plus its rise rate times `W` times `M`, adds one sensor step to the rate, and refuses a run that covered less than `R` of `W`. The limit, margin and ratio are the owner's and have no defaults. It is arithmetic on one measurement of one console in one state; it says nothing about the die at the moment of the run.

| Condition | What ends the step | Who acts |
| --- | --- | --- |
| The reset fires (expected, about 40 s) | the console resets | the landing place is written down |
| 55 s counted without a reset | stop writes, confirm idle, PSCI return, `RESET NOT SEEN` on the screen | none; a finding |
| The stop writes do not confirm idle | the loader halts with HOLD POWER (the C1 rule) | the person holds POWER at once |
| The screen stops updating before the arm completes | none in software | the person holds POWER at once |
| The console is hot to the touch or the Nyx case reading before the run is over the owner's start limit | the run is not started | the owner |
| After a reset that lands outside hekate | wait one minute, hold POWER 12 s or more, RCM with the jig and inject hekate | the person |

One run per approval, no automatic retry, and a rest between runs that the owner sets from the T2-L cooling it saw.

### C3: no deliberate bus hang

A bus hang on purpose is the one test here whose failure leaves the console stuck with the CPU unable to help. The aim is only to know that the timer ends a hang, so the order of safer evidence is:

1. Already in hand: Linux and L4T rely on this reset to recover hangs, and the owner's Switchroot console reports its reset reason (`ERISTA_T4_RECOVERY_DESIGN.md`).
2. C2: the reset lands, and where.
3. C2b: the reset comes with the CPU parked and no read in flight. The expiry then does not need the CPU. What it does not show is a pending AXI transaction that blocks the reset path itself.
4. T3-W: the reset is armed around the one window where a hang would matter (rail on).

A deliberate hang (a read of a gated block) is not designed. It would be reconsidered only if the owner asks for it after C2 and C2b, and then with the rail off, the fan off, and a stated way back. The T3 HOLD is answered by 2 to 4 plus the owner's decision, not by a hang.

## Dependencies

The device order is T2-L, C1, C2. C1 needs: the Mac build and audit of its package and the owner's approval. C2 needs C1, a landing-place plan (`ERISTA_T4A_RESET_PATH.md`) and a clean T2-L record that `wdt_wait_budget.py` accepts for its wait. C2b needs C2. T3-W needs C2, the temperature loop image (below) as the way to know the heat, and the T3 pass conditions of `ERISTA_T3_RUN.md`. The temperature loop does not depend on any WDT step.

## Open

- Whether a reset restores WDT0 to idle (a reset loop would show it).
- Whether the PMC2CAR reset (bit 15) or the system reset (bit 14) is the one that reaches the console's reset logic; Linux uses bit 15.
- The count after DISABLE on a second run (the single observation above).

## C2 as built (2026-12-04)

`//boot:diag_t4a3` is T4-A1's sources with `SWITCH_DIAG_T4A3` defined, so T4-A1's object and hash do not change. CONFIG is `0x00008285` (timer 5, period 40, bit 15 only). The wait replaces T4-A1's 0.5 s confirm: the core parks in `wfe` on the event stream, STATUS is read once a second (no screen drawing), and at 55 s the stop sequence runs and the result says `NO RESET` (stop code `0x0b0f`). The armed limit is 65 s. Unknown bits, an inactive STATUS, a count above 40 or an all ones read end the wait early and run the stop sequence. A reset ends the run, so the observation is the person's: the time from the last new line to the dark screen or restart. C2b is merged into C2: the wait is CPU parked and draws nothing, so there is no temperature loop to add. A second loader image would only add an I2C path to a run that holds the reset bit.

The object audit allows exactly one more `msr CNTKCTL_EL1` and one more `wfe` than the loader's exit wait (`--t4a3`); the device register accesses equal T4-A1's. Host tests: `t4a3_test` (reset at 40 s, no reset, stop failure, bad clock, step not drawn, no park routine, STATUS faults; mutants for the cap, the sampling, the count and active checks and the expiry record are killed) and `diag_t4a3_package_test`.
