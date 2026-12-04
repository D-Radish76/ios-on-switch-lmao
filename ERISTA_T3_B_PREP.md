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
3. T3 duty 51 with the off sequence, as T3-W (the watchdog armed around the rail-on window) after C1 and C2, or after an accepted POWER-hold plan. See `ERISTA_WDT_EXPIRY_DESIGN.md`.
4. Fan control with the curve and the limit, host tests first.

## Built on the host (2026-12-04, not approved to run)

| File | What it is | Tests |
| --- | --- | --- |
| `kits/SwitchFan/SwitchFanControl.h` | the loop between the TMP451 bytes (the T2 path) and the duty: refuses busy, open, extended range and exactly 0 C, refuses a drop over the owner's limit from a fresh reading, never refuses a rise, goes to the top step on a stale reading or a clock that went back, asks for the stop path after the owner's count of bad reads in a row | 11 tests, 5 hand mutants killed; the one survivor (`valid` ignored) is equivalent, because an invalid decode is 0 C and the zero rule refuses it |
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

1. T3-R is not run again (see the next section).
2. A temperature loop image: two or more T2 one-shot reads, no fan write, built on `SwitchFanControl.h`. New image, new audit, own approval.
3. T3 (fan at duty 51 with the off sequence), only after the WDT steps in `ERISTA_WDT_EXPIRY_DESIGN.md` answer the HOLD reason (C1, then C2 or an accepted POWER hold plan).
4. Fan control with the curve and the owner's limits, host tests first, one step at a time.

## T3-R: measured on 2026-11-27, no second run

`ERISTA_T3R_RESULT.md` records the run (22 reads, `STOP 0000`, hekate back by itself). The earlier line in this file that T3-R still needed an approval to run was wrong. What it measured is what T3's state check asks for: PWM clock on and reset released, `PWM_CSR_1` `0x00000000`, `LCD_GPIO2` `0x74`, `CAM1_PWDN` `0x59`, `SATA_LED_ACTIVE` `0x01`, `USB_VBUS_EN0` `0x101`, GPIO A5 and CC4 outputs driven low, S7 an input, V4 not a GPIO, `NO_IOPOWER` 0. A rerun of the fixed image would add only the two raw CAR words (bit 17 is already known from the FAN line), the lines the overlap hid (their bits are in the RAIL and TACH lines), and `PMC_PWR_DET_VAL`, whose digits are low confidence; its bit 21 reads clear in `005C3C2C`, and T3 stops with `0A05` before any write if that is wrong. No duplicate run is needed. What no read can show (fan rotation, tach edges, the 5 V rail) needs T3 itself.

## The temperature loop on the host

`boot/diag/t2/t2_loop.c` runs T2's real one-shot sequence and hands its bytes to `SwitchFanControl.h`. A run that stopped, read the two remote bytes differently, left the sensor out of shutdown or failed on the bus counts as a failed read, never as a reading. `t2_loop_test.cpp` drives it over T2's model: a steady sensor through the curve, an open diode, a sensor that never finishes, no acknowledge, a wrong ID, a 30 C drop, a rise to the stop limit, three failed runs with no reading yet, and a scripted bus for failures after the first bytes were read. Every register access of every run is checked against the union allowlist. 9 tests; of five hand mutants one survives as equivalent (`done_us`, which is nonzero whenever the run ended without a stop).

## Allowlist audit

`allowlist_union_test.cpp` compares the union with T2's and T3's own allowlists over 260 thousand values per register: for every T2 register the same answer, for every T3 register what T3 allows is allowed, and the only extra words are two PWM words (duties 76 and 102, which the curve needs). `raw_access_sources_test.py` shows that raw device pointers exist only in `diag.c` and the `*_access.c` files, at most one load and one store each, and that the T2 and T3 gates ask their allowlist before the raw call. These cover the sources; the object-level check of an actual image stays the Mac's `diag_mmio_audit.py`.
