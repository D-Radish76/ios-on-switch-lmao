# T4-A1-R run sheet (reads only)

`//boot:diag_t4a1r` (entry `ios-diag-t4a1r`, hekate name `iOS Diag T4A1R`, ident `iDiagA1R`) reads the five registers T4-A1 may read, in the boot environment T4-A1 would run in, and shows what it saw. It is built offline. It is not approved to run, it is on no card, and `boot` stays 0.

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

Not run: Bazel (not installed here), the image on any console.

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

- Whether a read of any of the five registers hangs in this environment: unknown, and the reason for a person to hold POWER.
- The read latency, the clock deviation and the 25 percent tolerance: unmeasured until a run.
- A pass here does not show that arming the watchdog is safe.
