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
- A loader that combines the T2 read path with the fan steps does not exist. Its allowlist is designed and tested on the host (above); the loader build, the object audit and the Mac run are not done.
- Nothing says the fan can be left running safely during a long XNU run; no temperature was measured during one.

## Order, each step its own approval

1. Owner decisions: the overheat limit; whether T3 stays on HOLD or T3-R (reads only) goes first. The author recommends T3-R first, because it moves no register.
2. A temperature read loop with the T2 path: two or more one-shot reads in one run, no fan write. Reuses measured MMIO (I2C1, 0x4C, one sensor write), but a new image needs its own audit and approval.
3. T3 duty 51 with the off sequence, only after the HOLD reason is answered (a WDT expiry observation, approval C, or an accepted POWER-hold plan).
4. Fan control with the curve and the limit, host tests first.

## Built on the host (2026-12-04, not approved to run)

| File | What it is | Tests |
| --- | --- | --- |
| `kits/SwitchFan/SwitchFanControl.h` | the loop between the TMP451 bytes (the T2 path) and the duty: refuses busy, open, extended range and exactly 0 C, refuses a drop over the owner's limit from a fresh reading, never refuses a rise, goes to the top step on a stale reading or a clock that went back, asks for the stop path after the owner's count of bad reads in a row | 10 tests, 5 hand mutants killed; the one survivor (`valid` ignored) is equivalent, because an invalid decode is 0 C and the zero rule refuses it |
| `kits/SwitchFan/SwitchFanAllowlist.h` | the union allowlist: 31 addresses (T2's 13 and T3's 20, two shared), 8 writable, each write limited to the words the T2 and T3 sources name, the PWM to hekate's off word and the duties 51, 76 and 102 | 8 host tests (neighbour sweeps, every 16 bit value at the sensitive words, the USB VBUS pad and the tachometer read only) with 7 mutants killed, and a Python test against `t2_regs.c`, `t3_regs.c` and `t3.h` (4 tests, 5 mutants killed) |

The limits (stop temperature, stale age, drop, bad count) are parameters with no default; the owner sets them. A loader that uses these headers is not written, so nothing reaches a register. The union allowlist covers the fan, the rail and the sensor only: no WDT, TKE or PMC write.

## Host work for B that needs no approval

| Item | Output | Pass |
| --- | --- | --- |
| Decide loop model (done in `SwitchFan` tests and in `SwitchFanControl`) | a host test that feeds sequences of readings (valid, stale, open, at the limit) to `switch_fan_decide` and the curve, and checks the duty and the stop request at each point | each sequence ends in the stated duty; a stale or invalid reading never lowers the duty |
| Allowlist union (done: `SwitchFanAllowlist.h` and its tests) | a host check that the T2 and T3 address lists have no overlap that changes a mode (read-only against write) | the union is listed with the mode of each address |
| T2 sensor bytes into the decode (done: `TheWordsTheT2RunRead...`) | `switch_tmp451_decode` run on the measured T2 raw words (`22.50`, `1F.F0`) | 34312 and 31937 mC (the screen's 34.3125 and 31.9375 C, truncated to a whole mC) |

Pass for any device step is written before it is asked for, with the operation, risk, recovery and the pass condition.

## Next device plan (proposal, nothing requested)

1. T3-R, reads only (already built; needs the owner's approval to run). It measures the fan state at the handoff and does not move a register.
2. A temperature loop image: two or more T2 one-shot reads, no fan write, built on `SwitchFanControl.h`. New image, new audit, own approval.
3. T3 (fan at duty 51 with the off sequence), only after the WDT steps in `ERISTA_WDT_EXPIRY_DESIGN.md` answer the HOLD reason (C1, then C2 or an accepted POWER hold plan).
4. Fan control with the curve and the owner's limits, host tests first, one step at a time.
