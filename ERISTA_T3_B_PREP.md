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

- The TMP451 read is measured (T2, 2026-11-26: ID 55, one-shot, remote 34.3125 C, local 31.9375 C), but only inside the T2 diagnostic. No code feeds a reading to `switch_fan_decide`, and no loader reads it twice in one run (age and staleness are untested).
- The overheat limit has no value. `switch_fan_decide` takes it as a parameter on purpose; the owner sets it.
- A loader that combines the T2 read path with the fan steps has no allowlist yet (T2 has 13 addresses, T3 has 20; the union is not audited).
- Nothing says the fan can be left running safely during a long XNU run; no temperature was measured during one.

## Order, each step its own approval

1. Owner decisions: the overheat limit; whether T3 stays on HOLD or T3-R (reads only) goes first. The author recommends T3-R first, because it moves no register.
2. A temperature read loop with the T2 path: two or more one-shot reads in one run, no fan write. Reuses measured MMIO (I2C1, 0x4C, one sensor write), but a new image needs its own audit and approval.
3. T3 duty 51 with the off sequence, only after the HOLD reason is answered (a WDT expiry observation, approval C, or an accepted POWER-hold plan).
4. Fan control with the curve and the limit, host tests first.

## Host work for B that needs no approval

| Item | Output | Pass |
| --- | --- | --- |
| Decide loop model (done: `AWarmingRun...`, 11 tests pass, one stale-age mutant killed) | a host test that feeds sequences of readings (valid, stale, open, at the limit) to `switch_fan_decide` and the curve, and checks the duty and the stop request at each point | each sequence ends in the stated duty; a stale or invalid reading never lowers the duty |
| Allowlist union | a host check that the T2 and T3 address lists have no overlap that changes a mode (read-only against write) | the union is listed with the mode of each address |
| T2 sensor bytes into the decode (done: `TheWordsTheT2RunRead...`) | `switch_tmp451_decode` run on the measured T2 raw words (`22.50`, `1F.F0`) | 34312 and 31937 mC (the screen's 34.3125 and 31.9375 C, truncated to a whole mC) |

Pass for any device step is written before it is asked for, with the operation, risk, recovery and the pass condition.
