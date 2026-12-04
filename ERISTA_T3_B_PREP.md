# Step B (T3 fan and temperature): what is ready and what is not

Nothing here is approved. T3 stays on HOLD (2026-11-28 02:33 JST, `ERISTA_T3_RUN.md`) and no register is touched by this page.

## What T4-A1 changes for B

It showed that timer 5 and WDT0 count with no action bit and stop by a read, with the six reviewed writes, on this console. It did not exercise an expiry, so it gives no recovery from a hung read with the 5 V rail on. That was the reason for the HOLD, and it is still open. A pass of T4-A1 is not a WDT reset result and not an XNU result.

## Ready on the host

| Item | State |
| --- | --- |
| `//boot:diag_t3` (20 reads, six writes, off sequence, 12 stop codes) | built and audited offline, never run |
| `kits/SwitchFan/SwitchFan.h` (word, curve, rpm, TMP451 decode, decide) | 9 host tests, no register access, used by no loader |
| T3-R (read-only fan state at the handoff, `ERISTA_T3R_DESIGN.md`) | designed and built, run not approved |

## Not ready

- No loader step reads the TMP451 (I2C1, 0x4C). The temperature input of the fan decision has no device-side code yet.
- The overheat limit has no value. `switch_fan_decide` takes it as a parameter on purpose; the owner sets it.
- No allowlist entries for the TMP451 reads.
- Nothing says the fan can be left running safely during a long XNU run; no temperature was measured during one.

## Order, each step its own approval

1. Owner decisions: the overheat limit; whether T3 stays on HOLD or T3-R (reads only) goes first. The author recommends T3-R first, because it moves no register.
2. A read-only TMP451 step (new MMIO reads, own approval, own allowlist).
3. T3 duty 51 with the off sequence, only after the HOLD reason is answered (a WDT expiry observation, approval C, or an accepted POWER-hold plan).
4. Fan control with the curve and the limit, host tests first.

Pass for any step is written before it is asked for, with the operation, risk, recovery and the pass condition.
