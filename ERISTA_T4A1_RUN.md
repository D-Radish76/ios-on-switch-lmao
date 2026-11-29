# T4-A1 run sheet (counter only)

`//boot:diag_t4a1` (entry `ios-diag-t4a1`, hekate name `iOS Diag T4A1`, ident `iDiagA1`) arms timer 5 and WDT0 with no expiry action bit, reads the status count across half a second, then stops the timer. It is built offline. It is not approved to run, it is on no card, and `boot` stays 0.

Mac record of `030ada8c2` (owner, 2026-11-29 15:20 JST): Bazel regression 2 of 2 PASS, base C test 139807 checks and extension C test 52705 checks with 0 failures, `diag_images` inspection exit 0, the twelve earlier hashes unchanged, diff exit 0.

Mac record of `a31478280` (owner, 2026-11-29 16:51 JST): Bazel regression 7 of 7 PASS, `diag_images` 13 inspections PASS, the twelve earlier hashes unchanged, diff exit 1 with only the added `diag_t4a1` line, Mac flat hash `99b2da98053922bc25a3103978437da79ff223c159fabf15f2c25a72a938bded`. `bazel build --config=ios17 //boot:diag_t4a1` failed: `diag_loader.py: error: unrecognized arguments: --t4a1`, so no `loader.uboot.bin` and the MMIO audit had no input. Cause: `loader.bzl` passes `--t4a1` but `diag_loader.py` never registered it, and it was missing from that script's flag dictionary and its `inspect_image` call. Linux checks use `diag_images.py`, which does not go through `diag_loader.py`, so they could not see it. Fixed in the next commit; `diag_loader_test.py` now checks that every flag `loader.bzl` passes is accepted by `diag_loader.py link` and reaches the inspection. The Bazel build and the audit on the built `loader.uboot.bin` are still to be run on the Mac.

Mac record of `8faf0ae58` (owner, 2026-11-29 17:17 JST): the fix works. Bazel build of `//boot:diag_t4a1` succeeds, the added flag regression tests pass 3 of 3, `AUDIT PASSED (T4-A1)` with audit exit 0, `diag_images` exit 0, the 13 hashes unchanged before and after, diff exit 0. Before the fix the regression was 7 of 7. Pre-run review: `ERISTA_T4A1_REVIEW.md` (two gaps found, not fixed).

Mac record of `8a751e3f2` (owner, 2026-11-29 19:49 JST): Bazel regression 8 of 8 PASS, build succeeds, `AUDIT PASSED (T4-A1)` with audit exit 0, `diag_images` 13 inspections PASS, the twelve earlier hashes unchanged, only `diag_t4a1` changed, Mac flat hash `aad54cb105fd1434d945fa59019f589ccc1b56f96d3a28530b4af0e6baa62118`. The Mach-O section attribute error of `258469551` is gone. Linux survey and kernel source cross-check: `ERISTA_T4A1_REVIEW.md`.

## What it does

| Step | Access | Stops the run if |
| --- | --- | --- |
| 1 Clocks | TMRUS reads for 10 ms against CNTPCT | CNTFRQ is not 19.2 MHz, TMRUS runs backwards, TMRUS and CNTPCT differ by more than 50 permille |
| 2 Before | reads TMR7 PTV, TMR5 PTV, CONFIG, STATUS | any word is nonzero or reads all ones |
| 3 PTV | writes `0xc003d090` to TMR5 PTV, reads it back | the readback differs |
| 4 CONFIG | writes `0x00000785` to WDT0 CONFIG, reads it back | the readback differs |
| 5 START | writes 1 to WDT0 COMMAND, reads PTV and CONFIG | either word changed, so an action bit appearing counts |
| 6 Confirm | STATUS, wait 0.5 s on TMRUS, STATUS | STATUS is inactive, the count did not fall, the expiry field is nonzero, the clocks disagree, the wait ends early |
| 7 Stop | UNLOCK `0xc45a`, DISABLE 2, PTV 0, then reads PTV and STATUS; up to three attempts in all, none after one reads idle | PTV is not 0 or STATUS is active after the third attempt: STOP_FAILED |

Every step has a screen line before it and a result line after it. A line that is not drawn and settled ends the run. The stop runs whenever any write was sent, after any stop code. Steps 1 and 2 write nothing, so a refusal there leaves the console as it was.

START, and the PTV and CONFIG writes, are sent once. A second send, or any send once the stop has begun, is refused at run time. A STATUS bit outside ACTIVE, the count and the expiry field while the timer runs stops the run (code `0xb0e`); after the stop only ACTIVE and PTV are judged. A read that lands past the 2 s deadline is a failed wait even if TMRUS reached the target, and the 5 s armed limit is judged on every wait read. A PASS needs no stop code, a confirmed stop and a stopped timer, so a final line that could not be drawn is never a PASS.

An exception while the timer may be armed runs the same stop sequence before anything is drawn. If the stop is confirmed the exception goes on as before. If it is not, or the exception came inside the loader's own stop, the screen shows STOP NOT CONFIRMED and the CPU halts with no reset. A second exception during that stop halts at once without drawing. The loader never takes the normal reset path while a stop is unconfirmed. The exception time stop does not make a hung bus access return, so it gives no recovery from an MMIO hang.

The CONFIG word has bits 12 to 15 clear. The allowlist holds six (register, value) pairs and nothing else; a CONFIG value with any of those bits is refused by the allowlist and by a compile time assertion. No word with a reset enabled is in this image. T4-A2 (reset enabled) and T4-P are on hold.

## Time limits

All of these are provisional and not a safety guarantee.

| Limit | Value | Clock |
| --- | --- | --- |
| Calibration window | 10 ms, at most 200,000 reads | CNTPCT, read count |
| Clock tolerance | 50 permille of the CNTPCT interval | CNTPCT |
| Wait target | 500000 us of TMRUS (two PTV ticks of 0.25 s) | TMRUS |
| Wait deadline | 2 s | CNTPCT |
| Wait read cap | the reads that fit in 2 s, from the calibration, 100 to 50,000,000 | read count |
| Armed limit | 5 s from START, checked after every drawn line | CNTPCT |

The model's 64 read cap is not used. On the console a read takes an unknown time, so the cap is derived from the calibration at run time, and CNTPCT bounds the wait separately. A frozen TMRUS ends at the deadline, a TMRUS that runs backwards ends as a clock fault, a slow TMRUS ends at the deadline, and a CNTPCT that never advances ends at the cap.

0.6 s against 0.5 s: the earlier design wrote 0.6 s as the minimum wait. That was a margin figure the model never enforced. The enforced rule is two PTV ticks, 0.5 s, and the status count must fall by at least one. 0.6 s is not used anywhere.

The wait is a poll. It is a departure from the project's interrupt rule, limited to 0.5 s of TMRUS and 2 s by CNTPCT, and needs the same review as T3's tach window.

An MMIO access that hangs cannot be recovered by software. Neither the cap nor the deadline can end a load that never returns, and the armed timer then keeps counting with no stop. The person holds POWER. Whether a POWER hold recovers the console in that state is not established. The screen says so.

Limits adjusted on 2026-11-30 from the T4-A1-R measurements (read about 7 us a loop pass, 2.6 to 3.5 us per timed read, deviation under 1 permille): calibration cap 5,000,000 to 200,000, wait cap factor 2 to 1, tolerance 250 to 50 permille. The times these counts give (about 1.4 s for the calibration cap and about 2 s for the wait cap at 7 us a read) are estimates from that one run. They end a poll by count, they do not recover a hung MMIO access, and they say nothing about a fault that moves TMRUS and CNTPCT together, since both come from the same 19.2 MHz source. A wait whose reads run more than about 4 times faster than they did in the calibration reaches the cap before 0.5 s has passed and ends as a safe WAIT stop with the timer stopped, so a stop of that kind says the read rate changed and not that the timer misbehaved.

## What a pass shows

PASS means the status count fell across 0.5 s of TMRUS and the stop read back idle. It does not prove that clearing bits 12 to 15 prevents a reset: no source says it does, and the model's behaviour with the expiry actions off is an assumption. The period is 30 s, so a reset inside the 5 s armed limit would be a finding about the hardware, not an expected outcome. If the console resets or powers off during a run, say so.

STOP_FAILED means PTV or STATUS did not read idle after three stop attempts. The line is red, the loader halts and does not reset, and the timer may still be counting. Hold POWER until the console is off.

## Card procedure and POWER hold plan (not executed; copying stays on hold)

Nothing is copied until the owner approves a run in writing. The package has the same four files as T3 with `t4a1` in the names: `switchroot/ios-diag-t4a1/bl31.bin`, `bl33.bin`, `script.txt` and `bootloader/ini/ios-diag-t4a1.ini`. The T3 card procedure in `ERISTA_T3_RUN.md` applies step for step with these changes:

- `diag_t3` becomes `diag_t4a1` and `ios-diag-t3` becomes `ios-diag-t4a1` in every command, and the list files are `~/t4a1-pkg.txt`, `~/t4a1-before.txt` and `~/t4a1-after.txt`.
- Step 3 searches for `diag-t4a1` and `diag t4a1`. The T4-A1-R entry `ios-diag-t4a1r` is a different name; stash its ini the way step 4 stashes the others.
- Step 5 must list exactly four paths. Steps 6 and 7 only after the written approval, and the diff must show the four added lines and `0` removed lines.
- Step 8 restores the stashed inis and compares with the before list.

If the screen shows no new line for 30 s, or a red STOP_FAILED line, or the console is dark and warm:

1. Hold POWER for at least 12 s, the time Nintendo gives for an unresponsive console (`ERISTA_T3_SAFETY_RESEARCH.md`). Do not shorten it because the screen went dark earlier.
2. Leave the console off for one minute, then enter RCM and load hekate. If it comes back, read the last line from the photograph and stop.
3. If it does not come back, do not retry the run. Charge it through the dock and keep it off.

What supports this: a POWER hold on a running hekate returned to RCM (the rehearsal in `ERISTA_T3_RUN.md`, screen dark after 3 to 4 s). What does not: nothing shows that a hold ends an armed timer or a hung bus read, because that was never rehearsed. The plan is the best one known, not a guaranteed way out. The 30 s and the 5 s limits are provisional and not safety guarantees. Take the photograph of the screen at every step.

## Read only measurements from T4-A1-R (2026-11-30)

The five registers T4-A1 reads were read 37236 times on the console in the same boot environment, with no hang. All four state words read zero in all 8 rounds, a read costs 2.6 to 3.5 us, `CNTFRQ` is 19.2 MHz and TMRUS agrees with CNTPCT to under 1 permille. Details and what they leave open: `ERISTA_T4A1R_RUN.md`. The limits above were re-evaluated against them in `ERISTA_T4A1_REVIEW.md`. The run is still on hold.

## Checks run offline (Linux, clang 18.1.3)

| Check | Result |
| --- | --- |
| Host test `t4a1_test.cpp` | 56 cases, 0 failures (gtest stand-in; the Bazel target is `//boot/diag/loader/test:t4a1_test`) |
| Mutation test `diag_t4a1_mutation_test.py` | 63 listed mutants, each rejected (a failing host test; the CONFIG word mutants fail to build on a static assertion); 4 CONFIG words with an action bit do not build; one removal (the zero window check in the calibration) is equivalent, the read cap refuses the same input, and is left out |
| Image inspection | `diag_images` 14 inspections passed |
| MMIO audit | `AUDIT PASSED (T4-A1)`, saved in `boot/diag/erista-t4a1-mmio-audit.txt` |
| Thirteen other hashes | unchanged against HEAD built with the same clang, including the executed `diag_t4a1r` |
| Flat hash | `diag_t4a1` 90627fb40b2b2a1836392f0709957b37ce3e182144fa76ba98a40bd3da3ca8ba (after the 2026-11-30 limit adjustment; was b2f0c3b5...) |

Not run: Bazel (not installed here), the image on any console. T4-A1-R, the read only pre-diagnostic that needs no timer arm, is in `ERISTA_T4A1R_RUN.md`.

## Mac commands

```
git pull
bazel test //boot/diag/loader/test:t4a1_test //tools/package/test:diag_t4a1_test //tools/package/test:diag_t4a1_mutation_test //tools/package/test:diag_mmio_audit_test //tools/t4a0:all
python3 tools/package/diag_images.py > /tmp/mac_hashes.txt; echo $?
diff <(grep -v diag_t4a1 /tmp/mac_hashes.txt) <(git show 030ada8c2:boot/diag/erista-diag-image-hashes.txt)
```

The Mac hashes use the Mac clang and differ from the Linux hash file; compare each Mac line against the Mac run of the earlier commit, not against the Linux file.

## Open

- That bits 12 to 15 clear means no reset: unknown.
- Counting with the expiry actions off and the STS count rule: unmeasured. Read latency and the clock agreement were measured read only by T4-A1-R and are far inside the limits.
- TMR5 and TMR7 addresses: from two NVIDIA driver sources and the DTB, no TRM table. The DTB's second watchdog reg `0x60005088` and its timer index 7 disagree for the legacy driver; the node is disabled.
- A POWER hold with an armed timer: not rehearsed.
