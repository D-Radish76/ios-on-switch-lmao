# T4-A1-R run sheet (reads only)

`//boot:diag_t4a1r` (entry `ios-diag-t4a1r`, hekate name `iOS Diag T4A1R`, ident `iDiagA1R`) reads the five registers T4-A1 may read, in the boot environment T4-A1 would run in, and shows what it saw. It ran once on the owner's console on 2026-11-30 JST and passed (record below). It is not approved to run again without a new written approval, it is back off the card, and `boot` stays 0.

It has no write: the image has no store to a device address, no write allowlist, no watchdog arm, no `USEC_CFG` write, no PMIC access and no `PMC_SCRATCH0` access. A read may still hang the bus. No software limit leaves a hung read. If the screen shows no new line for 30 s, hold POWER and follow the plan in `ERISTA_T4A1_RUN.md`; that plan is not a safety guarantee.

## What it reads

Only `TMRUS` `0x60005010`, `TMR5_PTV` `0x60005060`, `TMR7_PTV` `0x60005070`, `WDT0_CONFIG` `0x60005100` and `WDT0_STATUS` `0x60005104`, each as 32 bits. Every step is drawn before its reads.

| Step | Reads | Shows |
| --- | --- | --- |
| Clocks | none | `CNTFRQ`, which must be 19.2 MHz |
| Calibrate | `TMRUS` for 10, 50 and 200 ms of `CNTPCT` | TMRUS microseconds against `CNTPCT` microseconds, the deviation in permille, the read count |
| Latency | none, it uses the calibration reads | fastest, mean and slowest read in ns, the slowest per register |
| Words | the four state words once | `TMR7`, `TMR5`, `CONFIG`, `STATUS` |
| Repeat | the four state words, 7 more rounds 250 ms apart | whether any word changed or is all ones |

The waits use `CNTPCT` polling. They are bounded: a 10 s run limit stops the run, and a counter that does not advance ends a window after 5000000 reads.

## The line at the end

`T4A1 CHECKS HELD HERE. NOT A SAFETY GUARANTEE. BITS 00` means no bit is set. `T4A1 NOT READY. BITS nn` is red. The bits add up: 1 stopped early, 2 clock, 4 busy word, 8 all ones read, 16 word changed, 32 slow read. A nonzero stop code is `0xc01` denied, `0xc02` not shown, `0xc03` wrong `CNTFRQ`, `0xc04` window read cap, `0xc05` run limit.

The limits are the provisional T4-A1 ones: 25 percent clock tolerance, a nonzero state word is busy, 1 ms for a read is slow. The run measures the read latency and the real clock deviation so these can be judged. A held check does not prove that T4-A1 is safe.

## Checks run offline (Linux, clang 18.1.3)

| Check | Result |
| --- | --- |
| Host test `t4a1r_test.cpp` | 29 cases, 0 failures (gtest stand-in; Bazel target `//boot/diag/loader/test:t4a1r_test`) |
| Static test `diag_t4a1r_test.py` | sources, five reads, no store, glyphs, inspection, link, hash, audit |
| Mutation test `diag_t4a1r_mutation_test.py` | 30 removed refusals each fail the host tests; a mutant that does not build does not count; the allowlist check inside `timed_read` is unreachable with the register enum and is not mutated |
| Image inspection | `diag_images` 14 inspections passed |
| MMIO audit | AUDIT PASSED (T4-A1-R), saved in `boot/diag/erista-t4a1r-mmio-audit.txt` |
| Thirteen earlier hashes | unchanged |
| Flat hash | `diag_t4a1r` 01060d54153bb83457595ed1f3b5c6119a4be4e7e030cf15f6d616d01ede2326 |

Not run on Linux: Bazel (not installed there). The Mac and device results are below.

## Mac record of `1127102f9` (owner, 2026-11-30 JST)

Bazel build succeeds, Bazel regression 4 of 4 PASS, `AUDIT PASSED (T4-A1-R)` with audit exit 0, `diag_images` 14 inspections PASS, the thirteen earlier hashes unchanged. Mac flat hash `4ebf7c14767b99c5fde070788376122029a64ce0db4be0bacd936ffcff85ebca` (the Linux hash above differs because the compilers differ).

Package: `loader.uboot.bin` 93376 bytes, `bl33.bin` 954622 bytes stored once at offset `0x80000`. The four new files matched their SHA256 before the copy. The card went from 114 to 118 files and every existing file was unchanged.

## Device result (owner, 2026-11-30 JST, one boot): PASS

| Item | Seen |
| --- | --- |
| Console, boot flag | Erista, `BOOT=0`, EL1 state PASS |
| CNTFRQ | 19200000 Hz |
| Clock windows 10, 50 and 200 ms | displayed deviation 0 permille in all three (limit 250) |
| Read latency | mean 2760 ns, fastest 2604 ns, slowest 3489 ns |
| Timed reads when the latency line was drawn | 37204 |
| All reads | 37236, which is the 37204 plus 8 rounds of 4 state words |
| TMR7 PTV, TMR5 PTV, WDT0 CONFIG, WDT0 STATUS | `00000000` in every round |
| Rounds | 8, CHANGED NONE, NOT ZERO NONE, ALL ONES 0 |
| Bits and stop code | `BITS 00`, `STOP 0000` |
| Final line | T4A1 CHECKS HELD HERE. NOT A SAFETY GUARANTEE. |
| Hang | none; hekate came back by itself |
| Temperature | 34.6 C before, 35.6 C after |

The card was restored afterwards: the six existing inis are back, the stash folder is empty, 118 files in all, 117 with unchanged hashes. The one change is `.fseventsd/fseventsd-uuid`, which macOS writes. Folders macOS restricts were not inspected.

What the numbers say, and how far:

- The two counters agree to under 1 permille over 10 to 200 ms. TMRUS is derived from the same 19.2 MHz clock by the `USEC_CFG` ratio, so this checks that ratio and not that two independent oscillators agree.
- 37204 reads over about 260 ms of windows is roughly 7 us per loop pass. The 2.7 us mean includes the two counter reads that bracket each load, so the load itself is at most that.
- The four state words stayed zero for about 1.75 s of rounds. Nothing else touched TMR5, TMR7 or WDT0 in that time.
- It is one boot of one console. It does not prove that a write to these registers is accepted, that the count falls, what an expiry does, or that a POWER hold recovers an armed timer.

## Mac commands

```
git pull
bazel build --config=ios17 //boot:diag_t4a1r
bazel test //boot/diag/loader/test:t4a1r_test //tools/package/test:diag_t4a1r_test //tools/package/test:diag_t4a1r_mutation_test //tools/package/test:diag_mmio_audit_test
python3 tools/package/diag_images.py > /tmp/mac_hashes.txt; echo $?
python3 tools/package/diag_mmio_audit.py --t4a1r <disassembly> <flat image>
```

The Mac hashes differ from the Linux file; compare each Mac line against the Mac run of the earlier commit. The card procedure is the T4-A1 one in `ERISTA_T4A1_RUN.md` with `t4a1r` in the names, and it needs the same written approval.

## Open

- Whether a read of any of the five registers hangs in this environment: none did in 37236 reads of one run. A read may still hang on another boot, and a person still holds POWER.
- Read latency and clock deviation: measured once, above. The 25 percent tolerance is 250 times the measured deviation.
- A pass here does not show that arming the watchdog is safe. Re-evaluation of the T4-A1 limits and of the run decision: `ERISTA_T4A1_REVIEW.md`.
