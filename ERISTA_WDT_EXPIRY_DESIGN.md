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
| C1 | T4-A1's six writes with the reset action bit set in CONFIG (`0x8785`: bit 15 on, as Linux sets it), stopped after 0.5 s | one new CONFIG word | the stop fails with the action bit set and the console resets at about 120 s | the loader halts with HOLD POWER on a failed stop, the person holds POWER at once; this is also the first rehearsal of a POWER hold with an armed timer, so it is stated before the run, not discovered | same as T4-A1: `CLEAN_PASS`, count falls, stop confirmed idle |
| C2 | the same arm, then wait for the expiry, with a short period and a time cap on the screen | none beyond C1 | the console lands outside hekate (dark, stock, a loop) | wait one minute, RCM with the jig, hekate by injection; if a reset loop, hold POWER and RCM from the off state | the landing place written down, whichever it is; hekate back by RCM |
| C3 | repeat only if C2 landed in hekate by itself, with a hang (a bus read that never returns) instead of the wait | a deliberately stuck read | a hang the timer does not break | as C2, plus the 12 s POWER hold | the timer breaks the hang; this is the step the T3 HOLD waits for |

C1 does not need C2 to be approved, and a pass of C1 does not approve C2. C3 is designed only after C2.

Before C1 the host work is: a loader build `diag_t4a2` from the T4-A1 sources with the one CONFIG word changed in the allowlist and the audit, `t4a1_screen.py` accepting `8785` for that image only, and the WDT model scenarios for CONFIG `0x8785` released early (`heartbeat_released_*` already show a reset enabled arm released by UNLOCK, DISABLE, PTV 0 before the fourth expiry). Nothing is built yet.

## Open

- Whether a reset restores WDT0 to idle (a reset loop would show it).
- Whether the PMC2CAR reset (bit 15) or the system reset (bit 14) is the one that reaches the console's reset logic; Linux uses bit 15.
- The count after DISABLE on a second run (the single observation above).
