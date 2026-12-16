# Erista: the three diagnostic runs, T2-L, C1, C2

Status 2026-12-05 12:40 JST (T3-W): ran once on the Erista and hekate returned by itself after about 30 s; Nyx 29 to 31.2 C; card restored 11 of 11, 0 changed or missing; `boot/diag/erista-t3w-run-record.txt`. The screen verdict, STOP code and timer line were not reported, so no pass is recorded here beyond what is listed; a fan sound may have been heard. No rerun. `reset_seen` stays 0. See the T3-W section at the end. Status 2026-12-05 00:32 JST: C2 ran once (`erista-t4a3-run-record.txt`): the timer armed and started, six WAIT lines, the screen went dark about 40 s after the last line, no automatic return, POWER held about 5 s, then RCM and hekate by hand. Consistent with a WDT0 expiry reset at the derived 40 s; the reset cause was not read and the console's state right after was not looked at. C1's judge is CLEAN_PASS (exit 0) and its card restore was 9 of 9 OK.

Status 2026-12-04 19:37 JST: C1 returned RESULT PASS on the Erista (`erista-t4a2-run-record.txt`; the screen judge and the card restore were still being checked). The reset-enabled timer started, counted (119 to 117 in 500001 us) and stopped (PTV `00000000`, STOP `0000`). Known defect: the T4A2 screen's top and bottom text is still T4-A1's (for example NO EXPIRY ACTION BIT) while CONFIG `00008785` and the START line show the reset bit set; not fixed, no rerun for it. WDT reset itself is not shown by C1. Next is C2, on its own approval.

Status 2026-12-04 17:48 JST: T2-L is done (clean, `erista-t2l-run-record.txt`) and the C2 heat budget passed with candidate A, so candidate B is not needed. C1 and C2 each wait for their own approval.

Nothing here is approved or done. Each run needs its own written approval (operation, risk, recovery, pass condition). `boot` stays 0 and no run opens the next one. Order: T2-L, C1, C2, one run each, no retry after an abnormal result.

## What is built

| Run | Target and entry | Mac hashes | State |
| --- | --- | --- | --- |
| T2-L | `//boot:diag_t2l`, `ios-diag-t2l`, `iOS Diag T2L`, `iDiagT2L` | `erista-t2l-mac-hashes.txt` (candidate A, placeholder status) | Mac build, audit and package check passed. The status flag is not part of the image, so setting `OWNER_SET` leaves the hashes as they are |
| C1 | `//boot:diag_t4a2`, `ios-diag-t4a2`, `iOS Diag T4A2`, `iDiagA2` | `erista-t4a2-package-hashes-mac.txt` | Mac build, audit, package check and tests passed |
| C2 | `//boot:diag_t4a3`, `ios-diag-t4a3`, `iOS Diag T4A3`, `iDiagA3` | Mac package hashes recorded in `boot/diag/erista-t4a3-package-hashes.txt` (Linux flat `6473e00b…ee31`); `card_run.sh ios-diag-t4a3 check` reads them | Mac at `b7ffa0677`: Bazel binary audit PASS, `derived_check` exit 0 with all five images passing and C2's register accesses equal to T4-A1's, 117 of 117 tests |

## Card steps, one script for T2-L and C1

`tools/package/card_run.sh ENTRY ACTION PKG CARD`, entries `ios-diag-t2l` and `ios-diag-t4a2`. It is the T4-A1 card procedure as a script, tested on a scratch card (`card_run_test`). PKG is `bazel-bin/boot/diag_t2l/package` or `bazel-bin/boot/diag_t4a2/package`, CARD the mounted card (`/Volumes/"NO NAME"`).

```
tools/package/card_run.sh ios-diag-t2l check PKG CARD        # reads only: package against the hash record, card listed, collision check, dry run
tools/package/card_run.sh ios-diag-t2l apply PKG CARD --approved ios-diag-t2l    # only after the written approval
tools/package/card_run.sh ios-diag-t2l restore PKG CARD      # after the run: inis back, _ini_stash removed
```

`check` refuses a package whose four files differ from `erista-t2l-package-hashes.txt` (C1: `erista-t4a2-package-hashes.txt` plus `-mac.txt`), a card that already holds the entry and a card that does not look like the hekate card. `apply` refuses without the exact `--approved ENTRY`, moves every `ios-diag-*.ini` to `_ini_stash`, copies the four files without overwriting, and verifies them against the record. `restore` moves the inis back and prints how many lines of the old card changed or went missing (must be 0). Nothing is deleted except the emptied `_ini_stash`. The T2-L record's first three lines were built on Linux, so a mismatch in `check` means the record is wrong; nothing has been written by then. `card_run.sh` was not run against a real card.

The package of `97931839f` at `~/t4a1-verified-97931839f` is not touched. At the console: write the Nyx temperature and the time, photograph every new line. Recovery for every run: no new line for 30 s, a red line, or a dark warm console: hold POWER at least 12 s, wait a minute, enter RCM, load hekate. Whether a POWER hold ends an armed timer was never rehearsed.

## Screen judges

| Run | Command | Exit 0 means |
| --- | --- | --- |
| T2-L | `python3 tools/package/t2l_screen.py screen.txt > t2l-record.txt` | every line present, limits and plan as built, every pass a reading, code `0000`, readings on the sensor grid and under 50 C, times consistent. The record feeds the C2 heat budget |
| C1 | `python3 tools/package/t4a1_screen.py screen.txt --c1` | the count fell, the stop read back idle, the timer stopped |
| C2 | none | a return shows `NO RESET` (`0b0f`); the person's time note is the measurement |

`screen.txt` is the owner's transcription of the photographs. Both judges refuse the other run's screen.

## T2-L

| | |
| --- | --- |
| Operation | T2's TMP451 one-shot, 10 times, one per second, at most 20 s. No fan, PWM or rail write |
| New MMIO | the one-shot sensor write is repeated (T2 sent it once). Allowlist and object audit equal T2's |
| Risk | the I2C divisor write of T2 (`00FF0001`, not restored; hekate worked afterwards); the same prelude |
| Stops itself at | a reading of 50 C or more (`0C01`), 3 bad reads in a row (`0C01`), no reading (`0C02`), 20 s (`0C03`), any T2 bus code |
| Pass | `python3 tools/package/t2l_screen.py screen.txt` exits 0 on the transcribed screen |
| Owner sets first | `T2L_PARAMS_STATUS = "OWNER_SET"` in `boot/diag/t2l_params.bzl` (candidate A is in the file), then `python3 tools/package/t2l_params.py --require-owner-set` exits 0 |
| Conditions of the run (owner, 2026-12-04) | Nyx case temperature at most 35 C at the start; rest at least 5 minutes and until that temperature is met; one run per approval |
| Gives C2 | the record that `wdt_wait_budget.py` needs. Done: 26.37 mC/s, projected 31.164 C against 50 C, exit 0 |

### T2-L, from OWNER_SET to the screen record

Nothing below has been run. Steps 1 and 3 change the owner's tree or the card and each waits for its own approval; step 2 only reads.

1. Owner: set the status and commit it, so the approved commit is the built one. The status is not part of the image: the flat image stays `d23e7181…ab21` and the Mac hashes stay as recorded (checked here with the same values under both statuses).
   ```
   sed -i '' 's/^T2L_PARAMS_STATUS = "PLACEHOLDER"/T2L_PARAMS_STATUS = "OWNER_SET"/' boot/diag/t2l_params.bzl
   python3 tools/package/t2l_params.py --require-owner-set && echo OWNER_SET ok
   git commit -am "T2-L: OWNER_SET, candidate A"
   ```
2. Read only: build the package and check it against the record and the card.
   ```
   bazel build --config=ios17 //boot:diag_t2l
   PKG="$PWD/bazel-bin/boot/diag_t2l/package"; CARD=/Volumes/"NO NAME"
   tools/package/card_run.sh ios-diag-t2l check "$PKG" "$CARD"
   ```
   It must end with the dry run listing exactly the four files. A refusal means a changed package, a name collision or an existing `_ini_stash`; nothing has been written.
3. After the written approval: write the card.
   ```
   tools/package/card_run.sh ios-diag-t2l apply "$PKG" "$CARD" --approved ios-diag-t2l
   ```
4. At the console (the person who holds POWER, the way back above understood): the console off for at least 5 minutes before the run, hekate, Nyx: write the case temperature and the time, and go on only at 35 C or less. Launch `iOS Diag T2L` once. Photograph every new line. No retry after an abnormal result.
5. Judge and put the card back:
   ```
   python3 tools/package/t2l_screen.py screen.txt > t2l-record.txt; echo "judge exit: $?"
   tools/package/card_run.sh ios-diag-t2l restore "$PKG" "$CARD"
   ```
   `restore` prints `went missing: 0` when the old card is whole. Keep `t2l-record.txt`: the C2 heat budget reads it.

My reading of "rest at least 5 minutes": the console is off for 5 minutes before the run and the Nyx temperature condition is met at the start. Say if it should mean something else.

`card_run.sh` refuses `apply` over an existing `_ini_stash` (nothing is moved over an older stash), moves with no overwrite, and `restore` refuses without the before-list, refuses an ini that is back already or was not on the card when it was listed, and checks every restored ini against that list by hash.

## C1

| | |
| --- | --- |
| Operation | T4-A1's six writes with CONFIG `0x00008785` (timer 5, period 120, the PMC reset bit), counted for 0.5 s, then the stop sequence |
| New MMIO | one new CONFIG word |
| Risk | the stop fails with the reset armed: the console resets at about 120 s (derived, not observed). The loader halts with HOLD POWER and does not reset itself, so the person has the time |
| Recovery | hold POWER at once on a red line; whether the console lands in hekate, RCM, stock or dark after a reset is unknown (`ERISTA_T4A_RESET_PATH.md`) |
| Pass | `python3 tools/package/t4a1_screen.py screen.txt --c1`: the count fell, the stop read back idle, the timer is stopped |
| Mac | done; a rerun of `mac_all.sh` is enough |

### C1, from the card to the screen record

The same shape as T2-L; every step that writes waits for the written approval. Start conditions are the owner's: I assumed those of T2-L (console off 5 minutes, Nyx 35 C or less) and the run is once, no retry after an abnormal result.

```
bazel build --config=ios17 //boot:diag_t4a2          # already built and checked on the Mac at 065a9c47f; only if the tree changed
PKG="$PWD/bazel-bin/boot/diag_t4a2/package"; CARD=/Volumes/"NO NAME"
tools/package/card_run.sh ios-diag-t4a2 check "$PKG" "$CARD"                          # reads only
tools/package/card_run.sh ios-diag-t4a2 apply "$PKG" "$CARD" --approved ios-diag-t4a2 # after the written approval
# run once at the console, photograph every new line, transcribe to screen.txt
python3 tools/package/t4a1_screen.py screen.txt --c1; echo "judge exit: $?"
tools/package/card_run.sh ios-diag-t4a2 restore "$PKG" "$CARD"
```

A red line, or no new line for 30 s: hold POWER at least 12 s. With the reset bit armed and the stop failed, a reset is derived at about 120 s; the loader halts with HOLD POWER and does not reset itself.

## C2

| | |
| --- | --- |
| Operation | arm CONFIG `0x00008285` (period 40), park the core in `wfe` for up to 55 s with STATUS read once a second, then stop the timer and return by PSCI |
| New MMIO | none beyond C1 |
| Expected | a reset at about 40 s (derived from period 40 and four expiries of 10 s, not observed) |
| Risk | the console resets and lands outside hekate (dark, stock, a reset loop); the event stream does not wake `wfe`, so the wait does not end by itself (the armed timer is then the only way out) |
| Recovery | after a reset, wait a minute, then RCM and hekate; if it does not come back, do not retry, charge it on the dock; in a loop, hold POWER |
| What the person records | the time from the last new line to the dark screen or restart, and where the console went |
| Result | no pass line exists: a return shows `NO RESET` (stop code `0b0f`), and the person's note is the measurement |
| Needs first | a clean T2-L record (done, heat budget passed) accepted by `python3 tools/package/wdt_wait_budget.py --record t2l-record.txt --wait-s 55 --limit-c LIMIT --margin M --min-observation-ratio R` (limit, margin and ratio are the owner's), a clean C1, and the Mac build of `diag_t4a3` |

## C2 heat budget: what it needs and when candidate A is not enough

`wdt_wait_budget.py` projects the highest reading plus the run's rise per second, times the 55 s wait, times a margin. The owner sets three numbers: the limit, the margin and the minimum share of the wait the T2-L run must have covered. With start at most 35 C and the 55 s wait, the largest rise a 10 s run may show is:

| Limit | Margin | Ratio | Largest rise over the run |
| --- | --- | --- | --- |
| 50 C | 3 | 0.1 | 0.79 C |
| 50 C | 2 | 0.1 | 1.19 C |
| 55 C | 3 | 0.1 | 1.08 C |

These come from the tool's formula on a 10 s run starting at 35 C (checked with synthetic records, not measurements). A flat run projects about 36 C. The earlier session rose 1.1 C over minutes of hekate, Nyx and T2, so a 10 s rise near 0.8 C would be a heating rate far above that and is itself a finding.

Candidate A is not enough only if one of these holds: the run is shorter than ratio times 55 s (ratio 0.1 needs 5.5 s, so a 10 s run passes; a ratio of 0.25 needs 13.75 s and A fails it), the rise exceeds the table, or the record is not a clean pass. The smallest addition is then candidate B (60 s, 30 passes, in `ERISTA_T2L_PREP.md`) as a second T2-L run with its own approval: no new image feature, and a ratio of 1.0. Nothing is added unless the budget refuses.

## What the owner decides, in one list

1. T2-L: `OWNER_SET` for candidate A, the written run approval with the start conditions above.
2. C1: the written run approval.
3. C2: limit, margin and ratio, the landing risk accepted in writing, the written run approval.
4. For each: who is at the console and that the way back above is understood.

Suggested wording for the two approvals the owner can give now: "Write the T2-L package (hashes in `boot/diag/erista-t2l-package-hashes.txt`) to the card with `card_run.sh` and run T2-L once on the Erista, Nyx case temperature at most 35 C, no retry after an abnormal result." and the same with `ios-diag-t4a2` and `erista-t4a2-package-hashes*.txt` for C1.

T3-W waits for C2's landing result: `t3w.c` and the T3 hooks under `SWITCH_DIAG_T3W` exist, and the one fact they still need is whether a reset was seen.

## T3-W

C2's card restore is done (10 of 10 inis OK, 0 changed or missing); C2 is closed.

What C2 gives, kept apart:

| Kind | Statement | Basis |
| --- | --- | --- |
| Observed | the timer armed and started (PTV and CONFIG readback, START ok, six WAIT lines) | screen |
| Observed | the screen went dark about 40 s after the last line and stayed dark about 3 minutes with no return to hekate | owner's timing, not a clocked video record |
| Inferred, not shown | the darkness was a WDT0 expiry reset | the 40 s equals the derived period; no reset cause register was read, and the console was not looked at in the first seconds (RCM or not) |
| Observed | holding POWER about 5 s, then RCM and the hekate payload by hand, recovered the console, once | owner |
| Not shown | where the console lands after a WDT0 reset (it is only known that it was not hekate and not a visible screen) | |
| Not shown | the state of GPIO A5 or any rail across a reset | C2 never switched a rail |

The manual recovery is demonstrated for a console that is dark after the timer ran out. It says nothing about a hung XNU or a running fan.

Decision on `reset_seen` (2026-12-05, from C2's one run): it stays **0**. What C2 showed: the screen went dark about 40 s after the last line, no return to hekate, POWER held about 5 s, then RCM by hand. What it did not show: a reset cause, the console's state right after, or anything about GPIO A5, which C2 never touched. `LEAVE_ARMED` would rest on "the reset also turns the rail off", and nothing measured says so. It also lands dark, so the person holds POWER either way. With `reset_seen` 0 an unconfirmed rail gives `HOLD_POWER`: no timer write, the screen says HOLD POWER NOW. The constant is `SWITCH_T3W_RESET_SEEN` in `t3w.h`; a later measurement of the rail across a reset is what would change it.

| | |
| --- | --- |
| Target | `//boot:diag_t3w`, `ios-diag-t3w`, `iOS Diag T3W`, `iDiagW3`; replaces T3's run (T3 itself has not run) |
| Operation | T3's state reads, then the reset timer armed (PTV `C003D090`, CONFIG `00008285`, START) before GPIO A5 goes high; duty 51 for a few seconds; off sequence; the timer is stopped (UNLOCK, DISABLE, PTV 0) only after the rail latch reads off |
| New MMIO over T3 | six words of the TKE block (`60005060`, `60005070`, `60005100`, `60005104`, `60005108`, `6000510C`) and six allowlisted (register, value) writes; the same words and stop sequence as C1 and C2 |
| Risk | T3's own (the fan rail and PWM are first used), plus: if the rail is not read off, or the timer does not stop, the console resets at about 40 s and lands dark; whether that reset cuts the rail is unknown |
| Recovery | when the screen says HOLD POWER NOW, hold POWER about 5 s at once, then RCM and hekate; otherwise hekate returns by itself |
| Pass | T3's verdict PASS, STOP `0000`, the timer line `STOPPED AFTER THE RAIL READ OFF`, hekate back by itself with no dark gap |
| Window | arming to rail off is under 30 s (rail limit 15 s twice); the period is 40 |
| Mac | owner, 2026-12-05 12:23 JST (Mac HEAD `e645db95a` on `4856c0dd6`): `mac_all.sh` ALL PASSED (Bazel 120 of 120, four packages, `derived_check` five images, T3-W MMIO audit PASSED with 20 + 6 addresses, package check IDENTICAL). bl33 `e134c963...a505`, loader `ecf5c333...8c40`; all five hashes are in `boot/diag/erista-t3w-package-hashes.txt`, so `card_run.sh ios-diag-t3w check` can run. SD card write and the device run are not approved |

## iOS 17 direct boot, first real run

Owner, 2026-12-05 14:29 JST, `//boot:erista_ios17_boot` at `4f60669a5` (boot=1), 64 GB card with a hybrid MBR/GPT (FAT32 15.3 GB, APFS 47.2 GB), iPadOS 17.7.11 (21H461) on it. Real `bl33.bin` SHA256 `880fe41ffea1b0eb67950d4955a0e2fb15745ddd695e8dd217aa29a5fa5610f3`. Card hashes 5 of 5 after the re-insert.

| | |
| --- | --- |
| Observed | the Apple logo, the early marks of stages 1 to 21 in green, then the text `XNU VM INITIALIZED` and `ARM_VM_INIT RETURNED AFTER STAGE 21` |
| Observed | no change on the screen for about 30 s; the owner powered off by hand, hekate came back; no retry |
| Observed | Nyx 29 C before, 32.2 C after, a run of about 30 s |
| Observed | the fan spinning. The owner does not count it as evidence that the new cooling service ran |
| Established | `arm_vm_init` returned |
| Not established | whether the kernel hung after that or only drew nothing: the kernel draws no text in graphics mode and there is no `-v` console |
| Not established | whether the fan service, the SD driver or any later step ran, and what the fan service did |

The next run uses the same package with the post VM marks (`ERISTA_IOS17_DIRECT_BOOT.md`, "Boot progress after VM done"). Nothing is drawn from them yet.

## iOS 17 direct boot, second real run

Owner, 2026-12-05 16:42 JST, `71133a831` (boot=1), the post VM marks. Release and debug `switch_diag_link_test` PASS, boot=1 build OK, only `bl33.bin` updated (differential update), 5 of 5 hashes after the card was put back, FAT32 `fsck` 0.

| | |
| --- | --- |
| Observed | stages 1 to 21 green, all 24 post VM marks green |
| Observed | the text `XNU VM INITIALIZED`, `ARM_VM_INIT RETURNED AFTER STAGE 21`, `REACHED: FIRST TMP451 READ ACCEPTED`, `0000003E: ORIGINAL PID1 EL0 SYSCALL OBSERVED` |
| Observed | in another run the progress text updated until about 30 to 40 s, then it disappeared and only the Apple logo stayed |
| Observed | about 3 min after the start hekate showed 35 C; the fan was spinning; waiting longer changed nothing on the screen |
| Established | the kernel got through `bsd_init` and the root mount, the fan service started and accepted a TMP451 reading, launchd ran in EL0 and made syscalls |
| Inferred, not measured | the Apple logo is the first client frame, so userspace rendered at least once; the earlier text vanished because the display driver then scans its own surface (from the driver source) |
| Not established | where userspace stops, which process waits on what, whether backboardd and SpringBoard started, whether System Boot Complete came |

The next run uses the userspace status strip (`ERISTA_IOS17_DIRECT_BOOT.md`, "Userspace status strip").

## iOS 17 direct boot, third real run

Owner, 2026-12-05 23:35 JST, `bfe47a868` (boot=1), the userspace status strip. Mac checks 30 of 30 PASS, only the changed files updated on the card, 5 of 5 hashes after the card was put back. A video of about 121 s.

| | |
| --- | --- |
| Observed | at 28 s the strip read `UP 28S TICK 000000DB SOC 30.2C MAX 30.2C PWM 51 READ 0S AGO BOOT NOT COMPLETE`, launchd `1 T4 R0 W4 C37`, SpringBoard `27 T1 R0 W1 C5`, backboardd, datamigrator, migrationpluginwrapper, locationd and lsd `NONE`, `CRASH 0 LOADER FB FRAMES 0 EVENT ORIGINAL PID1 EL0 SYSCALL OBSERVED` |
| Observed | the strip was shown and updated until about 40 s, was gone by 60 s, and only the Apple logo stayed until about 120 s |
| Observed | the Apple logo had a vertical stripe pattern inside it from then on |
| Established | at 28 s the kernel was alive and the maintenance tick ran; the fan service read 30.2 C with PWM 51; the display driver had not shown a frame (`LOADER FB`, `FRAMES 0`) |
| Established | at 28 s launchd was up, SpringBoard existed with one thread waiting, and nothing the table follows had crashed |
| Inferred, from the driver source | the strip left the screen when the display driver began scanning its own surface, at the first client frame; the loader framebuffer is then not scanned |
| Inferred, not measured | the strip is not on the driver's frames because those frames did not pass through `swizzle` (the GPU copy, VIC copy and direct scan paths do not carry it), or because the overlay was refused, or because the band was off |
| Not established | whether the kernel or the temperature monitor stopped after 40 s. The strip being gone does not say it |
| Not established | the cause of the vertical stripes, why backboardd was not seen at 28 s, why SpringBoard had one thread, and whether a frame ever came from `swizzle` |

What the source says about the seven open points. None of it was measured on the device.

| Point | What the source says | Confidence |
| --- | --- | --- |
| Scanout switch | the first client frame switches window A from the loader's pitch surface to the driver's block-linear one (`startRotation`, `kBlockScan`) and enables double buffering; `boot_progress_prepare_scanout` then tells the strip the driver owns the screen | source reading |
| Moving from `LOADER FB` | `prepare_scanout` runs before the first copy in `kickOnce`, so the move happens at the first frame the driver builds, whatever path builds it | source reading |
| Erista stride, format, tiling, offset, coherency | the swizzle and band copy are panel-agnostic CPU code on a 720x1280 block-linear surface; `SwitchPortrait.h` and the loader both use 720x1280 portrait, so the geometry is the OLED's. The Erista-specific code in the display directory is panel and clock bring-up (`TegraDisplayErista.h`), not the scanout. No Erista branch in the drawing path was found | source reading; no measurement |
| When the overlay runs | only in `swizzle`, only while the band is enabled and ready, and only if the swizzle itself succeeded | source reading |
| No frames | the strip is composed on the loader framebuffer without a frame and kept in the band; with no frame there is nothing to carry it over | source reading |
| Vertical stripes in the logo | not found in the source. Candidates, none ranked: a block height or stride mismatch on the first rotation switch, display underflow on Erista's memory bandwidth, or cache coherency between the CPU swizzle and the display | unknown |
| SpringBoard one thread, backboardd absent | not found. At 28 s the window is early; the strip did not show whether backboardd had not started, or had started and exited | unknown |

The next run has the new strip lines (`ERISTA_IOS17_DIRECT_BOOT.md`, "Userspace status strip"): the display counters, the other processes, every exit and the last boot's durable mark. No display register is read or written and nothing is disabled.

## iOS 17 direct boot, fourth real run

Owner, 2026-12-06 04:44 JST, `fb77557df` (boot=1, record-4). Mac checks 30 of 30 PASS, card hashes 5 of 5, FAT32 fsck exit 0. Two readings, 196 s and 5226 s (87 min 6 s).

| | 196 s | 5226 s |
| --- | --- | --- |
| SOC, MAX, PWM, READ | 35.0 C, 35.0 C, 51, 1 s ago | 36.2 C, 36.2 C, 51, 0 s ago |
| CRASH, EXIT | 250, 706 | 577, 3537 |
| launchd | PID 1 | PID 1 |
| datamigrator | PID 318 | none |
| SpringBoard, backboardd | none | none (locationd and lsd also none) |
| display | `LOADER FB`, `SWZ 0` | `LOADER FB`, `SWZ 0`, boot not complete |

Reported by the owner: CRASH stayed at 577 (when it reached 577 is not in the report), the GUI never came, the strip and the temperature reading went on.

| | |
| --- | --- |
| Established | the kernel, the maintenance tick and the fan service ran for 87 minutes; the display driver never showed a frame, so the strip stayed on the loader framebuffer the whole time; SpringBoard and backboardd were not running at either reading |
| Established, from the source | `CRASH` has no cap and no rate limit: a 32-bit counter, one increment per crash-class exit (`status.c`, `crash.c`). A flat `CRASH` means no further crash-class exit, not a full counter |
| Established, from the source | a crash-class exit is a signal that dumps core, a code-signing kill, or an exit reason that asks for a report. `exit(n)`, SIGKILL and SIGTERM are in `EXIT` and not in `CRASH` |
| Arithmetic on the two readings | 327 crashes and 2831 exits between the readings, 0.065 and 0.56 a second on average, against 1.3 and 3.6 a second before 196 s. The averages hide when each count moved |
| Inferred, not measured | something is still started and exits about every 2 s without crashing, and crashes are rarer than before. launchd's documented default is no more than one start of a job every 10 s (`ThrottleInterval` in launchd.plist(5)); that is not read from the binary and not seen on the device |
| Not established | which processes crash, with what fault, whether one fault explains most of the 577, whether ReportCrash or another helper accounts for the clean exits, whether launchd stopped restarting a job, and why datamigrator was gone at 5226 s |
| Not established | that the crash and exit churn is the reason the GUI does not start, and that SpringBoard and backboardd were ever started |

What the open points need, in the order they can be had:

1. The card's own logs, no new build: `tools/package/read_run_logs.sh` (see `ERISTA_IOS17_DIRECT_BOOT.md`). Crash reports (`.ips`) would give the fault and the frames of crashes ReportCrash saw; `db/diagnostics` would give the kernel's and launchd's log lines if logd ran. Whether either exists is not known.
2. The new strip pages (this commit): names, first crash, shared fault, last crash, backboardd and SpringBoard exits. The line 5 and line 6 of page 1 of the 196 s and 5226 s readings (`OTHER`, `EXIT ... LAST`) were not in the report and would already name the last exit.
3. Nothing is disabled and no exception is handled differently in either.


## The card's unified log

Owner, 2026-12-07 03:02 JST. `read_run_logs.sh` at `e30c102f7` ran on the Mac: 5574 files, 0 crash reports, 5 `tracev3` files (4 empty, `0000000000000004.tracev3` 477128 bytes), 21 empty files. macOS `log show` refused the hand built archive; Mandiant's macos-UnifiedLogs decoded it to 12158 records, one boot UUID `5B5F2A87-EE05-491E-BB8E-2C9841254747`, kernel UUID `D6F7251D-BC46-3207-AFC4-AC4330BCF701`. The timestamps are in 1970 and do not match uptime, so they are not boot times.

| | |
| --- | --- |
| Observed | the strip text in the log: at 32 s `SPRINGBOARD PID27 BACKBOARDD PID58 LOCATIOND PID63 CRASH 0 EXIT 99`, at 63 s `DATAMIGRATOR PID137 LSD PID100 CRASH 0 EXIT 149 DISP LOADER FB` |
| Observed | `SwitchDisplay: first frame accepted`, `first frame on screen (3686400 bytes)`, `first direct frame flipped with no present job`, 3 presents, all direct, window A latched at `0x10000000` |
| Observed | `SwitchStall`: SpringBoard[27] main thread `0x114` blocked 2.1 s since 67.0 s, in a ulock, owned by thread `0x38c` (mach_msg receive), which waits on lsd[100] thread `0x42e` in a ulock with no owner |
| Observed | backboardd: `Software renderer! Simulating crash!`, `Display 1 current mode (16383 x 16383)`, `error 0xFFFFFFFFE00002C7 fetching current digital mode`, then `FB Count = 1`, `LCD 720x1280`, `display MiG server ready`, `automatic bootstrapping is complete`; SpringBoard: `Bootstrap success!`, `576x1024@1.25x 60Hz` |
| Observed | `SwitchBootstrap: activation failed: 89`; `SwitchDisplay: memory plan for window A alone refused (-19)`; logd asserts repeatedly at `logd + 105948` (`0x19DDC`) with `0x2`, four different kernel UUIDs harvested |
| Established, from the source | 89 is `ECANCELED`. `switch_migration_boot` returns it only when no migration is scheduled (`kern.switch_migration_home_ready` is 1) and the receipt is missing, or when an earlier receipt is failed or working and cannot resume. A direct boot has no payload, so this is the designed refusal, not a fault in the display or in the crashes |
| Established, from the source | `-19` is `-ENODEV` from `switch_emc_display_memory_reserve`: no `SwitchEMC` instance existed at window A's first latch. The line itself says the boot chain's latency allowance and PTSA then stay as left |
| Established, from the source | `0xE00002C7` is `kIOReturnUnsupported` |
| Established | the Data volume is readable from the Mac, so Data Protection does not hide these files; no `.ips` is in the folders the script reads |
| Established, owner 2026-12-07 03:14 JST | the log's kernel UUID `D6F7251D-BC46-3207-AFC4-AC4330BCF701` equals the LC_UUID of the current Mac `kernel.macho` (arm64), and the current `bazel-bin/boot/erista-ios17-boot/switchroot/ios/bl33.bin` has the SHA-256 `127270fcde65a9fbb060465c8f0c952a54b604882d1b1d71e4cbef991f6abfd7`, the same as `ios17-record-4.txt`. So the decoded boot ran the fourth run's kernel (`fb77557df`) |
| Established | logd harvested four kernel UUIDs, in order of first appearance `E2C0944D-5333-3541-94F1-F8AAAA7B1772`, `0AB07AB1-BF63-3D7F-9DA7-ED8FF8DE0B0B`, `6BBDDA98-0E40-33A5-80AF-189BDABE75CB`, `D6F7251D-BC46-3207-AFC4-AC4330BCF701`; the assertion at `logd + 0x19DDC` with `0x2` happened under all four. The other three were not matched to builds |
| Not established | whether the decoded boot is the boot of the 196 s and 5226 s readings: the same kernel booted more than once. The two fit one boot (CRASH 0 at 63 s, 250 at 196 s; datamigrator PID 137 then 318; SpringBoard PID 27 then none) and do not require it. If it was one boot, SpringBoard and backboardd started and were gone by 196 s |
| Inferred, not measured | the strip left the screen when the first client frame went direct, as `ERISTA_DEVICE_RUNS.md` had read from the driver source |
| Inferred, not measured | SpringBoard's 2.1 s wait ends in lsd's ulock with no owner, the same fingerprint as the emulator's wait for the Launch Services database to finish seeding (`NOTES.md`, M6 `0x338`) |
| Not established | whether `Display 1` is the panel or a second display, what logd's `0x2` is, whether the wait ended by itself, and anything about the 577 crashes (no crash report, no tally pages in this boot) |

The Launch Services wait cannot be read as a hang from 2.1 s. The emulator's seeding took more than 60 s of CPU in lsd, so a short wait at 67 s is what seeding in progress looks like and says nothing about the end.

## iOS 17 direct boot, fifth real run

Owner, 2026-12-07 10:02 JST. The kernel and driver sources are those of `09f7bce25` (nothing under `kernel`, `drivers`, `kits` or `boot` changed since; the commit was not reported). Mac: `ios17_mac_all.sh` ALL PASSED, 32 of 32 tests (7 run, 25 cached), boot=1 build, `record-5`, `update-check` replaced only `bl33.bin`, 5 of 5 hashes, FAT32 fsck exit 0. `bl33.bin` SHA-256 `168c97a494e3f8de066bc74e54e3fd7ab35ee1d8959e249822f69677da7e80af`.

| | |
| --- | --- |
| Observed, page 1, `UP 57S` | `SOC 31.2C MAX 31.3C PWM 51 BOOT NOT COMPLETE CRASH 0 EXIT 131`; launchd PID 1, backboardd PID 58, SpringBoard PID 26, datamigrator PID 108, locationd PID 63, lsd PID 100; `DISP LOADER FB SWZ 0` |
| Observed, pages 2 and 3 | `CRASH 0 EXIT 116 FIRST NONE TOP NONE LAST NONE`; backboardd and SpringBoard each `EXITS 0 CRASHES 0`, `NEWEST NONE`, `BEFORE NONE` |
| Observed | the three pages rotated every 18 s as designed; then the strip left the screen and a normal Apple logo stayed; nothing changed, and the owner powered off by hand at a time that was not recorded |
| Established | at 57 s the ledger held no crash and no backboardd or SpringBoard exit, and all five followed processes were running. Page 2's `EXIT 116` against page 1's `EXIT 131` means the two pages were read at different looks (the counter only rises), page 2 earlier |
| Not established | the crash count, the processes, the temperature and Boot Complete after the strip left; the page 2 name lines were not reported |
| Observed, card | 5577 files, 0 crash reports, 6 `tracev3` (`0004` 477128 bytes and the other five 0 bytes), 22 empty files, a fifth kernel UUID `9F5599F1-A5DE-3EC6-89C2-BC6D3DE1D4F0`, the `logd + 0x19DDC` assertion with `0x2` twice, MobileContainerManager `first boot cleanup complete` |
| Not established | whether `0004` changed (only its size was compared) and whether `9F5599F1` is this kernel's LC_UUID |

The `tracev3` files. Both counts rose by one with this run (5 to 6 files, 4 to 5 kernel UUIDs), which fits one new Persist file per boot, created empty. Nothing was added to `0004`. What empties the others is not known: logd may not have flushed its buffer before the power went (the one flush that exists came from a boot that ran far longer than this one's minute or two, if `0004` is run 4's), or the file size never reached a committed APFS transaction, or logd's own write failed. The card's block driver is write through (`NativeSwitchBlock.cpp`: no write cache, every completed write is on flash), so the card's cache is not the cause. The `logd + 0x19DDC` assertion has the form of an `os_assumes` soft assertion, which logs a failed call's return value and goes on; that is from memory, not read here. If so `0x2` is a return code, probably `ENOENT`, and logd carried on. Reading the code at that offset in the IPSW's `/usr/libexec/logd` would name the call.

## Seeing the strip after direct scan: options

Source reading, nothing run. The strip is written by `swizzle()` into the driver's own scanout surface, so it exists only while frames take the CPU copy path. In direct scan (`directOn`, set when the SMMU probe passed and `gpuCopy` and its completion source exist) window A scans the client's surface in place through a slot in the display's SMMU domain, and the GPU copy path writes a surface the GPU fills; neither carries the band.

| Option | Source says | Risk |
| --- | --- | --- |
| Band in the client's surface | the surface belongs to the client and is scanned in place | refused: writes into a client buffer |
| A kernel-owned window (B or C) over window A | an overlay needs `memoryAdmissionReady()`, which needs `SwitchEMC`; this boot has none (`-19`: `gEMC` null, `switch_emc_display_memory_ready` 0), so overlays are not admitted, and window A's latency allowance and PTSA stay as the boot chain left them. No recorded Erista run used windows B or C | first MMIO on those windows and a first memory plan on silicon, behind an owner approval; underflow and SMMU faults are the failure modes |
| CPU copy path only for diagnosis (no direct scan, no GPU copy) | `startDirect()` is the one place direct is switched on; `swizzle()` carries the band. 3686400 bytes a frame is about 221 MB/s of CPU copy at 60 frames a second on one core | `SWZ` has never counted a frame on the Erista, and the run-3 logo had vertical stripes of unknown cause; the path under test changes, so the crashes may too |
| A panic that shows the ledger | the display's panic hook (`restorePitchOnPanic`) gives window A back to the loader framebuffer, `SwitchPanicSave.c` draws the panic text there (no allocation, no lock), keeps the stackshot of every task with user frames and wait info in pstore, and with `reboot_s` 0 leaves the screen up for a photo | ends the run; the panic screen and the hekate return are not recorded as exercised on the Erista (no run in this file reports a panic; a WDT reset once landed dark in C2) |
| A file written by the kernel on Data | `SwitchNVRAM` writes `nvram.bin` from a thread call and fsyncs; `kern_exec.c` writes `panic-<UTC>.log`; `kernel/switch/vfs` opens files by `vnode_open` | a first kernel write of a debug file on the live Data volume, an owner decision; survives a hand power off only after an fsync that the APFS commits |
| UART | the project works without one (`NOTES.md`, "Debugging without UART"; `ERISTA_FIRST_XNU_BOOT.md`) | needs an adapter the owner has not reported |

## iOS 17 direct boot, sixth real run

Owner, 2026-12-11 11:06 JST. Commit `7002ec345`. Mac: 34 of 34 and the wide run 161 of 161 passed, `--status-file` boot=1 build ok. Boot-args `-apfs_shared_datavolume switch-no-sd-uhs=1 switch-status-file=1`. `bl33.bin` SHA-256 `c7c8f613d1d757d5c80e803e9b7f94abdc25a8b1e6f6492a6ce40276f577f0c4`. Card update 5 of 5, FAT32 fsck exit 0. No video. The strip vanished and a normal Apple logo followed. No crash storm this time.

| | |
| --- | --- |
| Observed | `status-0.bin` is 65536 bytes with five records in slots 0, 4, 5, 6 and 7. All five CRC32 values match when recomputed outside the kernel. Boot UUID `984304C2-97B5-4E1D-8F19-F6DA22AB5A08`, kernel UUID `F5684B61-EA93-3901-903F-587C5CEFA667` (the record-6 build) |
| Observed | records at 2.3, 32.9, 63.3 and 95.1 s. `CRASH 0` in all of them; `EXIT` 2, 99, 137, 175 |
| Observed, 95.1 s (`UP 93S`) | `SOC 27.3C MAX 27.3C PWM 51`, `BOOT NOT COMPLETE`, launchd 1, backboardd 58 (`T17 R3 W3 C0`), SpringBoard 26 (`T4 R0 W4 C0`), locationd 63, lsd 100, datamigrator none; backboardd and SpringBoard `EXITS 0 CRASHES 0` |
| Observed | `DISP DRIVER SWZ 0 SW 3 PR 3 DI 3` at 63.3 s, `SW 4 PR 4 DI 4` at 95.1 s. The rest of the line (`GC BY UF RJ RF`) was not reported |
| Observed | `SwitchStall`: SpringBoard[26] main thread `0x114` blocked 2.0 s since 63.4 s (pri 47) in a ulock, owned by thread `0x389` (mach_msg receive), which waits on lsd[100] thread `0x3e0` in a ulock with no owner. The text is cut there by the 600 byte stall line limit |
| Observed | the header words at offsets 116 and 120 are 89 and 89 in the 32.9 s record, 554 and 554 in the 63.3 s record, 4189 and 4189 in the 95.1 s record |
| Established, from `save.h` | offset 116 is `max_io_ms`, 120 is `last_io_ms`: wall milliseconds of one request (open, writes, `VNOP_FSYNC(MNT_WAIT)`, close). They are equal because each request was the longest so far. A record carries the counters of the writer before it, so the three values are the I/O times of the first, second and third request (about 2.3, 32.9 and 63.3 s). The 95.1 s request has no time in this file |
| Established, from the source | `SW`, `PR` and `DI` count completed swaps, presents and direct presents (`retireSwap`, `NativeLegacyDisplay.cpp`); `SWZ` counts frames through the CPU `swizzle()`. 0 `SWZ` with 3 and 4 direct presents means the frames came from the client, not from the strip |
| Established, from the source | the save writer is a `THREAD_CALL_PRIORITY_LOW` call. That group runs at priority 4 (`MAXPRI_THROTTLE`); the other diagnostic calls use `THREAD_CALL_PRIORITY_KERNEL` (81). The build has one core |
| Inferred, not measured | the I/O time grows about 6 times, then about 7.6 times, per 30 s. A write and fsync that waits behind a backlog on a slow SD card, or a priority 4 thread starved by lsd's CPU bound seeding, would both give this; the data cannot tell them apart |
| Inferred, not measured | SpringBoard's wait ends in lsd with no owner, the same fingerprint as the emulator's wait for the Launch Services database to finish seeding. Seeding took over 60 s of lsd CPU on the emulator, so a 2 s wait at 63 s is not a hang by itself |
| Not established | the owner's stop time (so whether the 125 s record was never due or never finished), the writer's `publish_ms` lag, whether the SpringBoard wait ended, the cut tail of the stall chain, why direct scan stays at 4 frames (no submission and a submission never retired both give the same counters) |

Owner, 2026-12-11 11:16 JST, run 6 power off: about 5 minutes after boot, not timed, "unlikely before 125 s" (approximate, not a measurement). If it holds, the writer built no record from 95.1 s to power off, and records were due about every 30 s (125, 155 and so on). Then the file stops while the boot ran on, which is the case `ERISTA_STATUS_FILE.md` ("Writer or kernel") separates by the `SwitchStatusFile:` log line. Not established: whether the log holds any record after 95 s. `tools/package/log_activity.py` answers that from the decoded card log.

Owner, 2026-12-11 11:52 JST, run 6 card log and status counters (the decode was read directly, `log_activity.py` run on it):

| | |
| --- | --- |
| Observed | `run6-decoded.jsonl` holds 12158 records, all with Boot UUID `5B5F2A87-EE05-491E-BB8E-2C9841254747`, all from `Persist/0000000000000004.tracev3`, kernel UUID `D6F7251D-BC46-3207-AFC4-AC4330BCF701` (the fourth run's kernel). The `process` field is null in every record. 0 records carry run 6's Boot UUID `984304C2-97B5-4E1D-8F19-F6DA22AB5A08` and 0 are `SwitchStatusFile:` lines |
| Established | the card holds no unified log of run 6. The decode is the same 12158 records the fifth run read; it spans 25.0 s and says nothing about run 6, so no stop cause can be read from it |
| Inferred, not measured | no boot since the fourth has put a record on the card: the fifth run saw five more `tracev3` files of 0 bytes, and a run 6 boot of about five minutes may have ended before logd flushed its buffer (the one flush that exists is from a much longer boot, if `0004` is run 4's). A logd that cannot write (the `logd + 0x19DDC` assertion, `0x2`, probably `ENOENT`) fits as well. The data cannot separate the two. The kernel's own file on the same volume was written, so a write to Data works |
| Observed, 32.9 s | `DISP LOADER FB OVL 0 SWZ 0 SW 0 PR 0 DI 0 GC 0 BY 0 UF 0 RJ 0 RF 0 FE 2 HW DBL DIR` |
| Observed, 63.3 s | `DISP DRIVER OVL 0 SWZ 0 SW 3 PR 3 DI 3 GC 0 BY 0 UF 0 RJ 0 RF 0 FE 14 HW ROT DBL DIR` |
| Observed, 95.1 s | `DISP DRIVER OVL 0 SWZ 0 SW 4 PR 4 DI 4 GC 0 BY 0 UF 0 RJ 0 RF 0 FE 15 HW ROT DBL DIR` |
| Not established | the cause of the stop of the status file (needs the writer's own phase times), and everything after 95.1 s |

Owner, 2026-12-11 12:17 JST, `logd` disassembled on the Mac from the IPSW (LC_UUID `F65F3793-7045-37BC-ACAC-47B490488799`, source version 1510.140.4, `__TEXT` at `0x100000000`; the UUID is the one in the earlier error log):

| | |
| --- | --- |
| Observed, disassembly | the function at `0x100019D40` calls `open` (`0x100019D68`) with flags `0x00100100`, `O_RDONLY | O_NOFOLLOW | O_DIRECTORY`; a result of -1 goes to `0x100019DB0`, which reads errno and calls `__os_assumes_log` (`0x100019DD8`); the assertion address `logd + 0x19DDC` is the instruction after that call. The close failure path joins the same call. On success it calls `0x100009A6C`, which runs `__os_trace_fdscandir_b` |
| Observed, disassembly | four callers pass a path: `os_trace_sysprefsdir_path` (`0x100007A0C`), `os_trace_app_cryptex_sysprefsdir_path` (`0x100007A30`), `os_trace_os_cryptex_sysprefsdir_path` (`0x100007A58`) and `os_trace_intprefsdir_path` (`0x100007A8C`, development builds only). All four use the format `%s/Subsystems` |
| Established | the assertion is the failed open of a logging profile directory, `<prefs dir>/Subsystems`, not `tracev3` persistence. The failing errno is 2 in the earlier log, so ENOENT is likely but the call's errno was not read from the binary |
| Not established | which of the four directories is missing, whether the same assertion occurs on the emulator, and whether it has anything to do with logd not flushing. The project's own material keeps no emulator `logd` log and no logd source; it only names `/private/var/preferences/Logging/Subsystems/` (the `/Library/Preferences/Logging` of this device) for its profile files, and `drivers/NativeMobileDisplay/logging` copies iOS 27's `/System/Library/Preferences/Logging/Subsystems` profile |
| Decision | no patch to logd and no directory created: nothing here ties the assertion to the missing log. A directory that is missing on a real device too (the development build one, the cryptex ones before they are mounted) would raise the same assertion there |

## iOS 17 direct boot, seventh real run

Owner, 2026-12-11 14:44 JST. Implementation `f130f65b1`, docs test `e4af1084e`. Mac: wide run 163 of 163, `record-7` built with `--status-file`, only `bl33.bin` differs from `record-6`, card update 5 of 5, FAT32 fsck exit 0. Kernel UUID `8D3E945E-8981-3D32-BEB6-9B8C4C02932A`, `bl33.bin` SHA-256 `dbda9c71344d8536ceeda115ece0907f33bd71296b8760919192d3c2e735d934`, boot-args `-apfs_shared_datavolume switch-no-sd-uhs=1 switch-status-file=1`. The strip vanished near 93 s and a normal Apple logo stayed. The device ran about 23 minutes (1380 s, as reported) before the owner turned it off. No lock screen.

| | |
| --- | --- |
| Observed | `status-0.bin` still holds run 6's five version 1 records. `status-1.bin` holds five version 2 records, Boot UUID `4C7CD5F6-EF3D-4541-937F-1ADD93D8C1AE`, kernel UUID equal to this build's. The reader says 5 records, 3 empty slots, 0 unreadable for both |
| Observed | records at 2.3, 33.0, 63.3 and 93.6 s. `CRASH 0` in all; `EXIT` 2, 100, 141, 180. At 93.6 s (`UP 93S`, `TICK 000002DC`): `SOC 27.2C`, `PWM 51`, `BOOT NOT COMPLETE`, launchd `T5 R1 W4 C47`, backboardd 58 `T17 R2 W4 C0`, SpringBoard 27 `T4 R0 W4 C4`, locationd 63 `T20 R2 W16 C42`, lsd 100 `T7 R1 W6 C151`; datamigrator and migrationpluginwrapper none; backboardd and SpringBoard `EXITS 0 CRASHES 0` |
| Observed | `DISP` at 33.0 s `LOADER FB ... SW 0 PR 0 DI 0 ... FE 2`; at 63.3 s `DRIVER ... SW 3 PR 3 DI 3 ... FE 14 HW ROT DBL DIR`; at 93.6 s `SW 4 PR 4 DI 4 ... FE 15`. `GC BY UF RJ RF` are 0 |
| Observed | the request before each record, ms (io, wait, open, write, fsync, close, cpu, runq): record 3 `68, 2.2, 15.4, 0.9, 52.6, 0.0, 2.3, 0.2`; record 4 `623, 4.0, 0.1, 138.5, 483.5, 0.0, 1.1, 0.9`; record 5 `37, 4.2, 0.0, 0.6, 36.3, 0.0, 1.0, 0.0`. Last record's writer counters: 4 requests, 3 ok, 0 failed, 0 short, errno 0, io 37 ms, longest 623 ms, retry 0, 0 events dropped |
| Observed | `SwitchStall`: SpringBoard[27] main thread `0x115` blocked 2.1 s since 63.0 s (pri 47), ulock, thread `0x378` in mach_msg receive, lsd[100] thread `0x3f0` in a ulock, `chain ends: the wait names no owner thread` |
| Observed | the record bodies carry no `LOAD`, `PROC`, `SD` or `FEWHY` line (owner) |
| Established, from the source | `looks 45` is the fourth periodic record: a periodic record is due at looks 0, 15, 30 and 45 (`looks % SWITCH_SAVE_LOOKS`, 15 looks of 2 s). Run 6 and run 7 both end on the fourth, with the same look time (93.6 s) and tick, because the cadence starts at launchd's exec. It is not a counter limit. The other limits are far away: 4096 records, 64 events, 5 failures in a row (the last record says 0 failed), 124 ring slots |
| Established, from the source | the look has no timer to re-register. It is asked for by the scheduler's maintenance tick (`switch_stall_tick`, `switch_status_tick`, due every 2 s) and runs on a ONCE thread call. The tick counter, 732 at 93.6 s, is one per 125 ms |
| Established, from the source | the strip leaves the screen when frames go direct. The band is written only by `swizzle()` (`SWZ`, 0 here) and a direct frame scans the client's surface in place, as the fifth run's section above reads it. So the strip's disappearance near 93 s is the fourth direct frame and says nothing about whether the look went on |
| Established, from the source and a host run | the records lack `LOAD` because `save_io` built the writer's view without `machine`, `procs` and `nprocs`, so `switch_save_compose_load` returned at once. `status.c`, `proc.c` and the look's copy were wired; the last step was not. The run 7 unit tests composed bodies with the view filled in by hand. A host run of the real `save.c` (`xnu_save_run_test`) reproduced it before the fix and shows the lines after it |
| Established, from the source and a host run | nothing in `save.c` stops after four records. Seven periodic records follow each other on the host; a writer that does not run writes nothing and the next run writes one record; a failed fsync is retried after 10 s. So the stop is outside the save logic: the look, the writer's thread call, or the I/O |
| Established, from the record | the 623 ms request was asleep, not waiting for the CPU: wait 4 ms, run queue 0.9 ms, CPU 1.1 ms, and 138 ms in the write and 483 ms in the fsync. The 37 ms request at 63.3 s was fast. The priority change is not what the record 4 slowness was about; run 6's 4189 ms has no phase words and stays unexplained |
| Inferred, not measured | at 93.6 s lsd used 151 ms of CPU in the last 2 s (7.5% of the one core) with one thread running and six blocked. On the emulator lsd was near 100% CPU through seeding (45578 ms at the first reading, `NOTES.md` M6). One sample: lsd is not CPU bound here at that moment, so it waits for something. What it waits on is not in the data |
| Not established | which of three things stopped the file after 93.6 s: the look (the maintenance tick or the look's thread call), the writer's thread call, or the request in flight (open, write, fsync or close that did not return). Whether the SpringBoard wait ended. Why lsd is mostly idle. Why the compositor stays at four frames (an idle compositor and a lost interrupt give the same `FE`) |
| Decision | no change to QoS 37; no patch to logd, lsd or the display; no disabled service. The `LOAD` wiring is fixed. The next data that can separate the three is the unified log of this boot, if logd wrote it (`ERISTA_STATUS_FILE.md`, "After run 7") |

Owner, 2026-12-11 16:13 JST, run 7 card log. `log_activity.py --boot-uuid 4C7CD5F6-EF3D-4541-937F-1ADD93D8C1AE` on the decode refused: `no record of Boot UUID 4C7CD5F6-EF3D-4541-937F-1ADD93D8C1AE. The log holds 5B5F2A87EE05491EBB8E2C9841254747: 12158 records`.

| | |
| --- | --- |
| Observed | the JSONL is 8676219 bytes with 12158 records, all Boot UUID `5B5F2A87EE05491EBB8E2C9841254747`, all from `Persist/0000000000000004.tracev3`, `process` null in every record. The decoder's stderr names no error. 0 records belong to run 7 |
| Established | it is the same decode as run 6's (the fourth run's log). The card holds no unified log of run 7, so the log cannot separate the three causes of the stop (`ERISTA_STATUS_FILE.md`, "After run 7") |
| Established | run 7 ran about 23 minutes, so "power off came too early for a flush" is weaker than it was for run 6 (about 5 minutes). It is not ruled out: the one flush that exists came from a boot of about 87 minutes |
| Not established | which of three: logd did not persist, the decoder missed records, or the kernel stopped early. The data does not separate them. The kernel's own file on the same volume was written, so a write to Data works |
| Decision | no further log work and no patch to logd. Run 8 uses the status file alone: `d171002cc` puts `PROC`, `SD`, `LOAD` and `FEWHY` in every record. No new diagnostic is added. QoS 37, the safety gates, the SD transfer settings (`switch-no-sd-uhs=1`) and the single core stay. Build, card update and boot of run 8 each need their own approval |

Owner, 2026-12-14 12:42 JST, the collected `tracev3` files of run 7 by size:

| | |
| --- | --- |
| Observed | `Persist/0001` to `0003` and `0005` to `0008`: 0 bytes each. `Persist/0004`: 466 KB. `Special/0001`: 0 bytes. Of the 9 files, only `0004` (the fourth run's) holds data |
| Established | the decode holds no run 7 record because the collected files hold no new data, not because the decoder dropped any |
| Not established | why nothing was persisted (logd's profile directory assertion, a flush that never came, or a boot that stopped before one). No further log work and no logd patch |

## iOS 17 direct boot, eighth real run

Owner, 2026-12-14 14:38 JST. Commit `641eb788c`. Mac: 37 of 37, wide run 164 of 164 (`xnu_save_run_test` included), `record-8` built, card update 5 of 5, FAT32 fsck exit 0. Kernel UUID `EDDFA9AD-3E1E-36D4-B6B7-1623027785B8`, `bl33.bin` SHA-256 `70a446e5b717ea8342bac8e6f5445593b85997d5c242533ade802a3047eb401e`, Boot UUID `EA5422A7-8D58-416D-9CBE-69D4EAD14F82`, boot-args `-apfs_shared_datavolume switch-no-sd-uhs=1 switch-status-file=1`.

| | |
| --- | --- |
| Observed | `status-0.bin` is 73728 bytes: 6 records, 3 empty slots, 0 unreadable. `status-1.bin` is 65536 bytes and holds run 7's 5 records. The owner confirmed `LOAD`, `SD`, `PROC` and `FEWHY` are in the bodies, so the `d171002cc` wiring fix works on the device |
| Observed | records through 124.1 s (`UP 124S TICK 000003CC`, looks 60). Runs 6 and 7 ended at 95.1 s and 93.6 s (looks 45). `CRASH 0` in every record; `EXIT` 2 at 2.3 s, 100 at 32.9 s, 135 at 63.2 s, 180 at 93.6 s, 190 at 124.1 s. Boot not complete. `SOC 31.5C`, `MAX 31.6C`, `PWM 51` |
| Observed | last record, threads (T total, R running, W waiting): launchd `T4 R0 W4`, backboardd `T17 R0 W6`, SpringBoard `T3 R0 W3`, locationd `T17 R1 W14`, lsd `T8 R1 W7`. DataMigrator and MigrationPlugin: none |
| Observed | writer, ms (io, wait, open, write, fsync, close, cpu, runq): record 3 `53, 2.2, 29.2, 2.4, 21.4, 0.0, 2.0, 0.2`; 4 `199, 2.7, 0.0, 0.4, 198.9, 0.0, 0.6, 0.1`; 5 `9, 4.3, 0.0, 3.0, 6.7, 0.0, 0.7, 0.2`; 6 `5, 0.7, 0.0, 0.6, 5.2, 0.0, 0.7, 0.3`. Last record: 5 requests, 4 ok, 0 failed, 0 short, errno 0, longest 199 ms, 0 events dropped |
| Observed | `SD`, cumulative (requests, MiB, busy ms, of ms, max latency): 2.3 s `996, 8, 783, 1190, 16975 us`; 32.9 s `6083, 473, 26511, 31799, 162639`; 63.2 s `12780, 974, 55830, 62143, 178204`; 93.6 s `16331, 1115, 66687, 92506, 178204`; 124.1 s `18268, 1231, 80903, 122959, 178204`. Errors 0 throughout |
| Observed | `PROC` (CPU ms, cumulative): at 63.2 s backboardd 881, datamigrator 69, lsd 2920, locationd 537, all `FIRST`. At 93.6 s backboardd 1383 (`+70 IN 19998 MS`), datamigrator 80 (`+10 IN 10103`), lsd 4323 (`+843 IN 19998`), locationd 537 `FIRST`. At 124.1 s backboardd 1440 (`+56 IN 30079`), datamigrator 80 (`+10 IN 10103`), lsd 11640 (`+7317 IN 30079`), locationd 537 `FIRST`. SpringBoard has no `PROC` row |
| Observed | display: 63.2 s `SW 3 PR 3 DI 3 FE 14`; 93.6 s and 124.1 s `SW 4 PR 4 DI 4 FE 15`. `SWZ`, `GC`, `BY`, `UF`, `RJ`, `RF` 0. `FEWHY 0` in all 6 records |
| Observed | stall, the same text in the 63.2, 93.6 and 124.1 s records: SpringBoard[26] main thread `0x114` blocked 2.0 s (since 61.0 s, pri 47), ulock, SpringBoard[26] thread `0x357` in mach_msg receive, `chain ends: the owner is a process or a workqueue, not a thread`. User `pc dsc 0x1cb780970`, `lr dsc 0x1dd56bf5c`, frames `0x187c8d228 0x187c8ceb8 0x187c8cac8 0x187cafd10 0x200d89ce0 0x18f7080e8 0x200d896b8`. Run 7's chain ended in lsd[100] thread `0x3f0` in a ulock |
| Derived, interval by interval (2.3-32.9, 32.9-63.2, 63.2-93.6, 93.6-124.1 s) | requests 5087, 6697, 3551, 1937. KiB per request 93.6, 76.6, 40.7, 61.3. Busy share of wall 84.1%, 96.6%, 35.8%, 46.7%. Busy ms per request 5.06, 4.38, 3.06, 7.34. MiB per wall second 15.2, 16.5, 4.6, 3.8. MiB per busy second 18.1, 17.1, 13.0, 8.2. Requests per second 166, 221, 117, 64. Wall minus busy per request 0.96, 0.15, 5.49, 8.38 ms |
| Derived | lsd's CPU from the cumulative values, which do not depend on the sampling window: 4323 - 2920 = 1403 ms in 30.4 s (4.6%), then 11640 - 4323 = 7317 ms in 30.5 s (24.0%). The `IN` spans differ (19998 and 30079 ms), so the two `+` increments are not the same window |
| Established, from the source | `busy` is worker time per card command (bus, card and bounce copies, not completions). The counters add reads and writes, so a slow write cannot be told from a slow read here. The 48 MHz 4-bit high-speed bus is about 22.9 MiB/s raw (the driver header's "~24 MB/s"); the bus clock itself is not in the status file |
| Established | the same stall text in three records is a begin line that stayed in the stall ring. A "ran again" line also goes into the ring (`stall.c`), and the owner's paste has none. It does not show that the wait lasted until 124 s: whether the ring held an end line is not in the report |
| Established | the `PROC` rows are not all new samples. datamigrator repeats `+10 IN 10103` and locationd stays `FIRST` at 537 in two records, so those rows were reused and say nothing about CPU after their sample |
| Inferred | until about 63 s the SD is the limit: 84 to 97% busy, 15 to 16.5 MiB/s of wall time, 17 to 18 MiB per busy second (75 to 79% of the raw bus rate). After 63 s it is not: it is idle 53 to 64% of the time and the requests per second fall. The wait begins at 61.0 s, where the SD stops being saturated, so a faster SD bus would shorten the first phase and does not explain the wait |
| Inferred | SpringBoard drew no frame between 93.6 and 124.1 s (`SW` and `FE` flat, `FEWHY 0`): the compositor was idle, not stuck. All three SpringBoard threads wait, and the awaited thread is in SpringBoard itself, in mach_msg receive. The service it waits for is not named by the chain |
| Not established | what the SpringBoard main thread waits for (the addresses are unsymbolicated); whether the wait lasted to 124 s; what lsd waits on while 7 of its 8 threads wait; whether the late requests are writes; why the file ends at 124.1 s (see the addendum: the run went on to about 360 s); whether a boot prefetch list exists on the card and was replayed; the CPU clock of the A57 on the Erista |
| Decision | no code change, no device run. QoS 37 and the safety gates stay. Next is the symbolication of the stall's addresses on the Mac, with the emulator's SpringBoard main thread at the same wait (`tools/emu/resolve_frames.sh`, `tools/emu/proc_wait_report.sh`) |

Owner, 2026-12-15 12:03 JST, the symbols of run 8's SpringBoard stall and the run's length.

| | |
| --- | --- |
| Observed | the device ran about 6 minutes (360 s). The Apple logo alone from about 70 s. Last record 124.1 s, so about 236 s have no record. No lock screen |
| Observed | the nine addresses resolved with `ipsw dyld a2s` and `21H461-arm64.a2s`. Top frame `___ulock_wait2 + 8` (libsystem_kernel) from `__os_unfair_lock_lock_slow + 212` (libsystem_platform). Then CoreServices: `_LSContextInitCommon(LSContext*, _LSDServiceDomain*, unsigned long, NSError**) + 760`, `LaunchServices::Database::Context::_get(_LSDServiceDomain*, unsigned long) + 108`, `-[LSApplicationRecord _initWithNode:bundleIdentifier:placeholderBehavior:systemPlaceholder:itemID:forceInBundleContainer:context:error:] + 276`, `-[LSApplicationRecord initWithBundleIdentifier:fetchingPlaceholder:error:] + 48`. Then ControlCenterServices: `___81-[CCSModuleRepository _queue_filterModuleMetadataByAssociatedBundleAvailability:]_block_invoke + 84`, BaseBoard `_BSCollectionFilter + 216`, and `-[CCSModuleRepository _queue_filterModuleMetadataByAssociatedBundleAvailability:] + 48` |
| Established | the frames are return addresses, so `_LSContextInitCommon + 760` is the instruction after a call. The function starts at `0x187c8cf30` (`0x187c8d228` minus 760) |
| Established | the wait is a user space lock. The kernel chain names an owner because `os_unfair_lock` records one: SpringBoard thread `0x357`, which is in mach_msg receive. So the main thread waits for a SpringBoard thread that holds the Launch Services context lock and itself waits for a reply. That thread's stack is not in any record, and the reply's sender is not named (`chain ends: the owner is a process or a workqueue`) |
| Established, from runs 6 and 7 | the same shape with a longer chain: main thread in a ulock, owner a SpringBoard thread in mach_msg receive (`0x389` in run 6, `0x378` in run 7), which waits on lsd thread `0x3e0` or `0x3f0` in a ulock with no owner. On the emulator lsd thread `0x338` in exactly that state was `_LAUNCH_SERVICES_CLIENTS_ARE_WAITING_FOR_THE_DATABASE_TO_FINISH_SEEDING` (a dispatch group wait, so no owner), the same thread class as here (`NOTES.md`, "M6 lsd's wait named") |
| Established, from the emulator record | the emulator's SpringBoard main thread also waited on lsd: from 15.7 to 16.7 s until 189.9 to 194.4 s in three runs; in the run that has lsd's CPU table (ended at 194.4 s) the end falls right after lsd's CPU stopped growing (45578, 63647, 64613, 64653 ms, thread `0x224` 61730 ms in `createAndSeedLocalDatabase`). The csstore mmap follows at about 198 s. The emulator's frames above `_sendSelector:withProxy:arg1:` were cut at 8 then, so whether that wait passed through `CCSModuleRepository` is not in the record. `known_good.json` pins a run (`ios17-erista-20261204-020738`, Boot Complete 491.8 s) that has the longer frame lines, on the Mac |
| Derived | the device reaches the wait at 61.0 to 63.4 s (runs 8, 7, 6) where the emulator reached it at 15.7 to 16.7 s, 3.7 to 4.0 times later. The emulator's clock counts instructions at 1 ns each (`tools/emu/README.md`: "close to the A57's CPU time"), so its seconds are CPU work without I/O waits |
| Derived | lsd's CPU at 124.1 s is 11640 ms against about 64650 ms on the emulator at the end of seeding. If it is the same work, about 53 s of CPU remain: 53 s at lsd's 24% share of the last interval ends near 345 s of uptime, at a full core near 177 s. The 4.6% share of the interval before gives over 1100 s. Run 8 stopped at 360 s without a record after 124.1 s, so none of these was tested |
| Derived | the SD in the last interval: 14.2 s busy of 30.5 s, and 116 MiB moved. At the raw 48 MHz rate (22.9 MiB/s) the wire time is 5.1 s of the 14.2 s, and at about 90 MiB/s (UHS) it is 1.3 s. A bus 4 times faster saves about 3.8 s of 30.5 s (12%) in this interval. In 32.9 to 63.2 s the wire time is 21.9 s of 29.3 s busy, so the same gain is about 16 s of 30 s |
| Derived | in the last interval the listed processes use about 24% of the core, the SD is 47% busy, and the two together stay under 100%. The record covers five processes (launchd, backboardd, SpringBoard, locationd, lsd); every other process and the kernel (APFS, the bounce copies, interrupts) are not in it, so how much of the core was idle is not known. The SD is idle about half the time with 8.4 ms between requests. That fits a request chain that alternates CPU and one SD command at a time, and it fits a core busy with unlisted work equally well. Neither is measured |
| Established | no code in the repository changes Launch Services behaviour. The Launch Services database is built by lsd at first start, and nothing here seeds, copies or replaces it. The only Launch Services related code is `kernel/switch/boot/icon_cache.c` (the icon cache), `drivers/SwitchBootstrapMigration/check_donor.py` (names the `LaunchServicesMigrator` among the migration plug-ins it checks), and the boot prefetch of the cryptex volumes' files (`SwitchCryptex.cpp`), which reads in bulk what a boot has read before |
| Not established | whether a Launch Services database from an earlier device run exists on the Data volume (a `LaunchServices-5028-v2.csstore` with a size and a time) and whether lsd is rebuilding or reading it; what thread `0x357` is doing and which request it waits on; whether a boot prefetch list exists on the card; whether the device's main thread wait is the emulator's first wait or a later one; why the file ends at 124.1 s while the device ran to 360 s (runs 6 and 7 ended at 95.1 s and 93.6 s, with 5 and 23 minutes of run). The last record's writer counters show nothing failed, so this is not a failed write; whether the kernel itself was running after 124.1 s is not known |
| Decision | no direct patch of the Launch Services wait. No code, UHS, MMIO, voltage or multicore change. Next: read the known-good emulator run's SpringBoard records and lsd's CPU table, on the Mac, and set the device's times next to them |

Owner, 2026-12-15 12:35 JST, the known-good emulator run `ios17-erista-20261204-020738` (`switch-no-gpu switch-no-bt`, `kernel.log` SHA-256 `4e23e6a5aa28ef042315580c58e44de29263e3e99d50dc8cf0bce20f81802448`), read on the Mac with `proc_wait_report.sh` into `run8-emu-comparison.txt` (246632 bytes) and `run8-emu-lsd.txt` (265949 bytes). Not read here; the lines below are the owner's report.

| | |
| --- | --- |
| Observed | the nine addresses of run 8 (`pc 0x1cb780970`, `lr 0x1dd56bf5c`, frames `0x187c8d228` to `0x200d896b8`) are the same nine in the emulator's first SpringBoard main thread stall, which carries more frames (from `0x200d895b0`). So `CCSModuleRepository`, `LSApplicationRecord` and `_LSContextInitCommon` are on the known-good boot's path too |
| Observed | emulator wait 1: SpringBoard[26] main thread `0x10e` from 12.1 s, ulock, SpringBoard thread `0x176` in mach_msg receive, then lsd[96] thread `0x1e1` on a run queue (pri 47). `ran again 155.4 s after it blocked`, at 167.5 s. In the earlier runs the end was at 189.9 to 194.4 s; this run's end is earlier |
| Observed | emulator wait 2: from 167.8 s, `mach_msg receive` on a special reply port, `no receiver pid recorded`, sync link 4 `NO_LINKAGE`, message sent to the reply port no, link lost yes. Stack `_FBSystemShellInitialize + 692`, `-[BKSSystemShellService _checkIn] + 264`, BSXPC proxy and message, `_xpc_connection_send_message_with_reply_sync`. `ran again 314.8 s after it blocked`, at 482.6 s, the same time backboardd thread `0x1d8` left `main+0x81e90`. System Boot Complete 491.8 s |
| Observed | lsd CPU increments by round (round, uptime s, ms): 2 41.0 1137; 3 71.1 3136; 4 101.2 16872; 5 131.3 19199; 6 161.4 19186; 7 171.4 3363; 8 191.5 71; 9 221.5 9; 10 251.5 1609; 11 281.6 1993; 12 311.6 3839; 13 341.7 1035; 14 371.7 61; 15 401.8 5; 16 431.9 14; 17 461.9 5; 18 482.6 171; 19 492.7 12. Final 73258 ms |
| Observed | other pids: `com.apple.migrat[114]` 41.0 to 171.4 s, CPU 101 ms; `[220]` 191.5 to 311.6 s, 5869 ms; `installcoordinat[238]` 191.5 to 492.7 s, 22692 ms; `com.apple.migrat[265]` 341.7 to 461.9 s, 73381 ms; `com.apple.migrat[310]` 482.6 to 492.7 s, 2159 ms |
| Derived | lsd's CPU share of each 30.1 s round on the emulator was 56% (101 s), 64% (131 s), 64% (161 s); the CPU before the end of round 8 is 73258 - 8753 = 64505 ms, which agrees with the 64.6 s of the earlier run. On the device lsd had 4.6% (63.2 to 93.6 s) and 24.0% (93.6 to 124.1 s), and 11640 ms in total at 124.1 s |
| Derived | the seeding burst starts on the emulator in the round ending at 101.2 s (after 4.3 s of CPU at 71.1 s) and on the device in the interval ending at 124.1 s (after 4.3 s of CPU at 93.6 s), so the device's lsd is later by a factor near 1.3 at that mark, not by the 3.7 to 4.0 of the SpringBoard wait's start. The emulator's seconds count instructions, so no time on one side is a prediction for the other |
| Derived | 63.2 to 93.6 s on the device: lsd 4.6% of the core, the SD 35.8% busy, backboardd and datamigrator under 1%. About 59% of that interval has no listed process computing and the SD idle. `EXIT` rose by 45 there (100, 135, 180, 190 at 32.9, 63.2, 93.6, 124.1 s: 35, 45, 10 per interval). Where the time went is not in the records: kernel work, processes without a `PROC` row (launchd, SpringBoard) and timed waits are all open |
| Established | the emulator's boot has two waits in SpringBoard's main thread: the Launch Services context (1), then the system shell check-in (2). Wait 2 ended together with backboardd's migration call, which supports H1 of `ERISTA_IPADOS_ROADMAP.md` (the check-in reply is held until `dataMigratorDidComplete`). Wait 2's CPU is in the wrapper pids, mostly `[265]` (73.4 s, `_CLInternalPerformMigration` in the earlier runs) and `installcoordinationd` (22.7 s) |
| Established, from the source | the boot prefetch (`SwitchCryptex.cpp`) writes its list only from a boot whose System Boot Complete hint arrives within `kRecordBackstopS` = 180 s of the cryptex mounts (the window closes 5 s after it); at 180 s a recording boot keeps nothing (`no System Boot Complete 180 s after the mounts: the N reads logged are not kept`). The emulator's Boot Complete is 491.8 s, so neither the emulator nor the Erista can have written a list with this tree. The constant's comment says the 11-04 boots reached SpringBoard 110 to 135 s after the mounts, the OLED board's numbers |
| Established, from the source | the list is `<System cryptex image path>.boot-prefetch`: a 96 byte header (`SWCHPF02`, version 2, both cryptex images' size, file id, mtime sec and nsec, run count, file count, FNV-1a 64 of the runs) and 16 byte runs (file id, first page, pages, image index). A list is refused when the magic, version or any image key differs, when it holds no run or more than 262144, and when the runs fail the checksum. A replay uses 4 threads, at most 3 x 512 KiB on the card, at the SD driver's high class, ahead of the foreground. A run whose file is gone counts as missing, a run past the file's size is cut (`switchRunPageIn`), the volumes are read only, so a wrong list costs wasted reads and nothing else. After a boot that reaches Boot Complete the list is dropped when files are missing, when it holds more than 768 MiB, or when the foreground read more than 64 MiB and half again of the list outside it |
| Established | the early SD phase has a floor without UHS: 974 MiB at 22.9 MiB/s is 42.5 s of wire time against the 63 s measured. A perfect prefetch could save at most about 20 s there and nothing in the later phase. The foreground reads larger than a list would help only where the boot's reads are cryptex files; the root volume's own files (`/Applications`, daemons) are not covered |
| Not established | whether the card holds a `.boot-prefetch` file (it should not, by the rules above) or a `LaunchServices-5028-v2.csstore` from an earlier run; whether the emulator's disk and the card's container are the same image (the list key needs the same file ids and times for the two cryptex images); what the emulator's log says about the prefetch (`SwitchBootPrefetch:` lines) |
| Decision | no patch to the Launch Services wait, and no copy of an emulator-made Launch Services database: its consistency with the device's container, users and app registrations is not shown. The wait is on the known-good path, so what differs is how long it takes. No code, UHS, MMIO, voltage or multicore change; no run 9 yet |

Owner, 2026-12-15 12:44 JST, the emulator's process CPU for rounds 1 to 4, taken from `run8-emu-lsd.txt`. The saved report holds no initial cumulative values, so the owner worked them back from the final totals and the round increments (rounding possible). Round, uptime, then backboardd, locationd, datamigrator, lsd in ms: 1, 14.2 s, 438, 33 (reference only), 62, 1541; 2, 41.0 s, 1413, none, 225, 2678; 3, 71.1 s, 3328, none, 341, 5814; 4, 101.2 s, 5198, none, 457, 22686. The device at 63.2 s: backboardd 881, locationd 537, datamigrator 69, lsd 2920.

| | |
| --- | --- |
| Derived | read against the emulator by progress, not by clock: the device's backboardd reaches 881 ms at 63.2 s where the emulator reaches it near 26 s (2.4 times later), datamigrator 69 ms before the emulator's first round (more than 4 times), lsd 2920 ms near 43 s (1.5 times). The ratios are times to a milestone, wall time against instruction time, and they differ by process |
| Established | the table does not give the A57's clock. The processes are at different stages and the device's wall time includes SD waits that the emulator's clock does not count. No claim about the clock is made from it. The ones that would be comparable (CPU of a short, fixed piece of work) are not in the records |
| Implemented, host tests only | `switch-prefetch-window=<s>` (this commit; `ERISTA_BOOT_PREFETCH.md`). The default stays 180 s; 180 to 7200 is accepted; anything else is refused and logged; the value is read in 64 bits; the Boot Complete plus 5 s rule, the 65536 entry log, the `SWCHPF02` format and the key and checksum checks are unchanged. `cryptex_map_test` 9 of 9 on the shim; three changed bounds in `switchRecordingKept` and `switchPrefetchWindow` were each caught. `cryptex_source_test` is new text that needs gmock, so only its patterns were checked here by hand. Not run: Bazel, the kernel build, the emulator |
| Established | the emulator opens the card with `snapshot=on`, so a recorded list is discarded at exit. The emulator shows function only (recorded, accepted, replayed, no missing file); its clock is instructions, so speed is not visible there |
| Built 2026-12-16, host tests only | the opt-in kept card: `--keep-card` (a qcow2 overlay in the run directory over the run's VMDK, never replaced, kept after a normal or abnormal end, the backing files' size and mtime checked at the end), `--continue-card RUN` (a replay boot over RUN's overlay, which is not written), `prefetch_extract` (takes `.boot-prefetch` out of the Preboot volume of a raw copy attached read only, after QEMU has ended) and `read_run_logs.sh inventory diskNsM --card diskN --role Data|Preboot` (size, inode and mtime of `*.csstore` or `.boot-prefetch` and the cryptex images; a search that could not enter a folder exits 3 and never reports "no match"). Without the flags the emulator command is unchanged. Not run: Bazel, the emulator, `qemu-img`, `hdiutil`, `diskutil` on a real image; the tests use fakes of them |
| Established, 65536 entry cap | a recording boot stores the first 65536 reads (the XNU record function, the same text in both trees, increments a counter and writes only below the capacity); later reads are counted and printed as `reads not kept`. A longer window cannot grow memory. Whether a 900 s emulator boot reaches the cap is not known until `grep "not kept" kernel.log` |
| Design | moving a list to the card (identity checks, key handling, refusal conditions) and how to judge run 9 are in `ERISTA_BOOT_PREFETCH.md`. The move is not built; the card write needs its own approval |
| Options for the record loss, from existing features | (1) judge run 9 by what the file holds up to 93.6 s, which all of runs 6 to 8 reached: SpringBoard's stall begin time, the SD busy share and MiB at 32.9 and 63.2 s, lsd's CPU at 93.6 s; (2) the owner's own observation of the screen and the time of power off; (3) the length of `status-N.bin` in 8 KiB slots, which says whether the writer started another request (73728 bytes is 9 slots, so run 8's writer never extended the file after its sixth record). Nothing existing explains the stop: `save.c` has no limit near it, the look is a kernel priority call, the writer is QoS 37. A tighter cadence before 93 s or a new field would be a change and is not proposed |
