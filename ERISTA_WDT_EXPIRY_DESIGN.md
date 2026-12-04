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

Still to do before a request: the Bazel rule that runs the patch, the object audit of a Bazel-built C1 image (Mac), and the WDT model scenario for `0x8785` released early (the QEMU source is not in this session, so it is not written).

### C2: the fallback and the period

The loader must not depend on the reset to end. Plan: period 40 (a reset about 40 s after the arm, derived), the same six writes, then a poll of TMRUS only. If TMRUS shows 55 s without a reset, the loader runs the stop writes, confirms idle and returns by PSCI as every earlier image does: a missing reset is then a finding ("the action bit did not reset the console") and not a hang. The screen before the arm shows the planned reset time and the cap. Nothing in C2 is built.

### C3: no deliberate bus hang

A bus hang on purpose is the one test here whose failure leaves the console stuck with the CPU unable to help. The aim is only to know that the timer ends a hang, so the order of safer evidence is:

1. Already in hand: Linux and L4T rely on this reset to recover hangs, and the owner's Switchroot console reports its reset reason (`ERISTA_T4_RECOVERY_DESIGN.md`).
2. C2: the reset lands, and where.
3. C2b: the reset comes with the CPU parked and no read in flight. The expiry then does not need the CPU. What it does not show is a pending AXI transaction that blocks the reset path itself.
4. T3-W: the reset is armed around the one window where a hang would matter (rail on).

A deliberate hang (a read of a gated block) is not designed. It would be reconsidered only if the owner asks for it after C2 and C2b, and then with the rail off, the fan off, and a stated way back. The T3 HOLD is answered by 2 to 4 plus the owner's decision, not by a hang.

## Dependencies

C1 needs: the audit of its image on the Mac and the owner's approval. C2 needs C1 and a landing-place plan (`ERISTA_T4A_RESET_PATH.md`). C2b needs C2. T3-W needs C2, the temperature loop image (below) as the way to know the heat, and the T3 pass conditions of `ERISTA_T3_RUN.md`. The temperature loop does not depend on any WDT step.

## Open

- Whether a reset restores WDT0 to idle (a reset loop would show it).
- Whether the PMC2CAR reset (bit 15) or the system reset (bit 14) is the one that reaches the console's reset logic; Linux uses bit 15.
- The count after DISABLE on a second run (the single observation above).
