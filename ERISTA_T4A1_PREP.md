# T4-A1: preparation for the device run

Written 2026-12-04. The owner approved the preparation on 2026-12-04 11:04 JST. The run itself is not approved: the owner gives a final written approval after reading this and the Mac results. Nothing here copies a file to a card, starts the console or touches a register. `boot` stays 0, the feature mask stays 0, T3 and T4 are not waived.

Marks: **measured** (on the console), **model** (host model, not hardware), **read** (from sources), **unknown**.

## What T4-A1 does

Arms timer 5 and WDT0 with no expiry action bit, reads the status count across 0.5 s, stops the timer, shows the result, waits 15 s and returns to hekate with PSCI `SYSTEM_RESET`. Details and limits: `ERISTA_T4A1_RUN.md`. Reads before it: T4-A1-R ran once on the console (2026-11-30) and read the five registers 37236 times, no hang, all state words zero (**measured**).

## Final audit of the six writes (2026-12-04, source reading plus the saved audit)

All six go to the TKE block `0x60005000` and nowhere else. Each is one 32 bit store through one function.

| # | Register | Address | Word | Meaning | Checked |
| --- | --- | --- | --- | --- | --- |
| W1 | TMR5 PTV | `0x60005060` | `0xC003D090` | enable, periodic, 250000 us | static assertions in `t4a1_regs.c`: bits 31 and 30 set, low 29 bits are 250000 |
| W2 | WDT0 CONFIG | `0x60005100` | `0x00000785` | timer 5, period 120, bits 12 to 15 clear | static assertions: no action bit, source 5, period 120 |
| W3 | WDT0 COMMAND | `0x60005108` | `0x1` | start counter | the one start word in the allowlist |
| W4 | WDT0 UNLOCK | `0x6000510C` | `0xC45A` | the unlock pattern | the pattern of Linux's `tegra_wdt.c` and the kernel heartbeat |
| W5 | WDT0 COMMAND | `0x60005108` | `0x2` | disable counter | after W4 only |
| W6 | TMR5 PTV | `0x60005060` | `0x0` | timer stopped | after W5 |

Findings:

- The allowlist holds exactly these six (register, value) pairs. Any other write, including any CONFIG with a bit in `0xF000`, is refused before the address is formed (`switch_t4a1_may_write`; host test, 63 mutants).
- The saved audit (`boot/diag/erista-t4a1-mmio-audit.txt`) lists one store to a device address in the whole image, `switch_t4a1_write32`, called only by the gate. The only other device addresses formed in code are two reads of the prelude (`0x70000804` HIDREV, `0x7000F9D8` the fuse word). No PMIC, PMC, GPIO, CAR, SD or I2C address is formed.
- START, PTV and CONFIG are sent once; a second send, or any send after the stop began, is refused at run time.
- The order matches Linux's driver: PTV, CONFIG, START to arm; UNLOCK, DISABLE, PTV 0 to stop. The model refuses a DISABLE without the unlock (**model**, `wdtmodel_test`).
- W2 stays in the register after the stop (`0x785`). hekate's own start clears the watchdog state it uses; T4-R after hekate's init read zero (**measured**), and this state is not cleared by T4-A1 itself. The next run's before-check (step 2) would show it if it persisted.
- Not established: that bits 12 to 15 clear means nothing fires. The model says so; no source or measurement on this console does. The period is 30 s and the armed limit 5 s, so a reset inside the run would be a hardware finding.
- The wait is a poll of 0.5 s on TMRUS with a 2 s CNTPCT deadline, a departure from the project's interrupt rule, accepted in the run sheet and bounded by count and time.

Result: nothing in the image writes outside the six words above. The audit does not make the run safe: a bus read that never returns is not left by any software limit.

## Host checks run for this preparation

| Check | Result |
| --- | --- |
| `diag_t4a1_test` (allowlists, inspection, link, audit record, hashes) | 30 of 30 |
| `diag_mmio_audit_test` | 13 of 13 |
| `diag_t4a1_mutation_test` | 3 of 3 (about 265 s) |
| `diag_loader_test` | 46 of 46 |
| `t4a1_screen_test` (new) | 6 of 6 |
| `diag_package_check_test` (new) | 7 of 7 |
| `diag_hash_compare_test` (new) | 7 of 7 |
| `wdtmodel_test` with the new T4-A1 and release scenarios | 2 of 2 on the patched model |

Bazel, the Mac clang hashes and any device are not part of these.

## Build and hashes (Mac, from the repository root)

```
git pull
git rev-parse HEAD
bazel build --config=ios17 //boot:diag_t4a1
bazel test --config=ios17 //boot/diag/loader/test:t4a1_test //tools/package/test:diag_t4a1_test //tools/package/test:diag_t4a1_mutation_test //tools/package/test:diag_mmio_audit_test //tools/package/test:t4a1_screen_test
python3 tools/package/diag_images.py > /tmp/mac_hashes.txt; echo $?
PKG=<the path bazel prints for //boot:diag_t4a1, ending in package/>
(cd "$PKG" && find . -type f | sort | xargs shasum -a 256) | tee ~/t4a1-pkg.txt
```

The list must have four lines: `switchroot/ios-diag-t4a1/bl31.bin`, `bl33.bin`, `script.txt` and `bootloader/ini/ios-diag-t4a1.ini`. `audit` must end with `AUDIT PASSED (T4-A1)` and `diag_images` must report 14 inspections with the thirteen other hashes unchanged against the Mac build of an earlier commit (the Mac clang gives hashes that differ from the Linux file). Record the commit, `loader.uboot.bin` SHA-256 and `~/t4a1-pkg.txt` together. The Linux flat hash of `diag_t4a1` is `90627fb4...` for reference only. The commit that is run is the one whose hashes are recorded: a later commit means a new record.

## Mac record of `97931839f` (owner, 2026-12-04 11:23 JST)

Commit `97931839f84a416001379f04880843120f0fe04d`. Bazel 5 of 5 pass, `diag_t4a1_mutation_test` passes (213 s). `diag_images` exit 0, 14 of 14 inspections. `llvm-objcopy` was missing, so Homebrew LLVM 23.1.7 was installed and put on PATH: `diag_images` now uses that clang, not Apple's. Package path `bazel-out/darwin_arm64-fastbuild/bin/boot/diag_t4a1/package`. `inspection.txt`: `D0 loader inspection passed`. No card was written and no device was touched.

| Item | SHA-256 |
| --- | --- |
| `diag_t4a1` flat image (`diag_images`, Homebrew clang 23.1.7) | `4c43196423d4d306e6c1367523ed2e63227717b092125ebedb3e9d5cebe2724b` |
| `loader.uboot.bin` | `6294963c2c628b7d46463825e99c36c58b6051181bfcd17d76bfdb243220b8a4` |
| `bootloader/ini/ios-diag-t4a1.ini` | `73a26a1d6f5835ac693882c517ba930d7a5c5a7bc160518220b31f47d2154ff2` |
| `switchroot/ios-diag-t4a1/bl31.bin` | `dea0ecd406cd110b8d475641900ed23223d24d32dd5cef4d8a9ea2459c34e2b4` (the pinned file, the same as the known good iOS run's) |
| `switchroot/ios-diag-t4a1/bl33.bin` | `7fca8c427ccfc430d8a63e74bfef8bc43644aa3fbb8d14029492278f811a13fb` |
| `switchroot/ios-diag-t4a1/script.txt` | `f762d2a30ce57ee1a4f38a96f7e2c2bc8e347669814dedb07d615dec48da01ef` |

The `diag_images` hash and `loader.uboot.bin` are different files: the first is the flat binary from the host clang, the second is the loader Bazel links with its own toolchain, wrapped in a legacy image header. The run uses the package, so the package hashes above are the record. The Linux flat hash (`90627fb4...`, clang 18) is not comparable with either.

## Four final checks (Mac, repository root)

Set once:

```
O=$PWD/bazel-out/darwin_arm64-fastbuild/bin/boot/diag_t4a1
PKG=$O/package
```

**1. The 13 other images, with the compiler you have now.** A hash is only comparable with another from the same clang, so the baseline is built again with Homebrew clang; the earlier Apple clang records are not used.

```
git worktree add /tmp/t4a1-base 1127102f9
(cd /tmp/t4a1-base && python3 tools/package/diag_images.py > /tmp/base_hashes.txt)
python3 tools/package/diag_images.py > /tmp/head_hashes.txt
python3 tools/package/diag_hash_compare.py /tmp/base_hashes.txt /tmp/head_hashes.txt --changed diag_t4a1
git worktree remove /tmp/t4a1-base
```

Pass: `SAME` and `13 images compared`. `1127102f9` is the commit of the executed T4-A1-R record, and the only loader inputs that differ from it to this commit are `t4a1.h` and `t4a1_time.c` (checked here with `git diff --stat 1127102f9 HEAD -- boot/diag/loader boot/loader boot/handoff kits/SwitchBoard tools/package`; `SwitchBoard.h` itself is unchanged). So any difference in the other images is a compiler or tool difference to find before the run, and no difference is what the sources predict. `diag_hash_compare.py` refuses to compare when the clang lines differ.

**2. T4-A1's own MMIO audit on the Mac's linked loader.** The audit reads `loader.dis`; the second command rebuilds it from `loader.elf` so the file is not taken on trust.

```
llvm-objdump -d --no-show-raw-insn $O/loader.elf > /tmp/t4a1.dis
cmp /tmp/t4a1.dis $O/loader.dis && echo dis-same
python3 tools/package/diag_mmio_audit.py --disassembly $O/loader.dis --uboot-image $O/loader.uboot.bin --t4a1 | tee /tmp/t4a1-mac-audit.txt
echo $?
```

Pass: exit 0 and the last line starts `AUDIT PASSED (T4-A1): the image holds exactly the seven listed timer register addresses, each once`. Section 3 must name `switch_t4a1_write32: str w1, [x8]` as the one store and `switch_t4a1_access` as its only caller. The instruction addresses differ from `boot/diag/erista-t4a1-mmio-audit.txt` (another compiler), so compare the words and function names, not the offsets. A `cmp` that differs means the Bazel `loader.dis` came from another objdump than yours: use the file you made. Keep `/tmp/t4a1-mac-audit.txt` with the run record.

**3. `loader.uboot.bin` against the package's `bl33.bin`.** `bl33.bin` is the pinned U-Boot with the script, the loader and the DTB at fixed slots (the loader at offset `0x80000`). The check rebuilds the whole package from the pinned inputs and the loader, and compares all four files byte for byte.

```
python3 tools/package/diag_package_check.py --package "$PKG" --loader $O/loader.uboot.bin
```

Pass: `IDENTICAL`, with the four package hashes above printed. Any `problem:` line names the file that differs. It writes nothing into the package.

**4. The recorded hashes against the package.**

```
(cd "$PKG" && find . -type f | sort | xargs shasum -a 256) | tee ~/t4a1-pkg.txt
```

Compare the four lines with the table above; the list must have exactly four lines.

## Mac record of the final checks at `f85e53302` (owner, 2026-12-04 11:31 JST)

| Check | Result |
| --- | --- |
| 13 other images, rebuilt at `1127102f9` and at HEAD with the same Homebrew clang | `13 images compared`, `SAME` |
| T4-A1 MMIO audit on the `loader.dis` made from the Mac's `loader.elf` with Homebrew `llvm-objdump` | exit 0, `AUDIT PASSED (T4-A1)`; the one store is `switch_t4a1_write32: str w1, [x8]`, its caller is `switch_t4a1_access`; the seven timer register addresses confirmed |
| `cmp` of that `.dis` with Bazel's `loader.dis` | **differs at char 2 of line 2**; the cause is not yet known (open, below) |
| `diag_package_check.py` | `IDENTICAL`; the four recorded package hashes match; `loader.uboot.bin` `6294963c...` sits at `bl33.bin` offset `0x80000` |

The verified package is kept as it is: no rebuild. The recorded hashes are in `boot/diag/erista-t4a1-package-hashes.txt`.

The `cmp` difference: line 2 of an `llvm-objdump -d` listing is normally the `path: file format ...` header, which holds the path the tool was given. Bazel gives it a `bazel-out/...` path and the Mac command above gave `$O/loader.elf`. That is the likely cause, but it is not shown. Settle it without rebuilding:

```
diff <(tail -n +3 /tmp/t4a1.dis) <(tail -n +3 $O/loader.dis) | head
head -3 /tmp/t4a1.dis; head -3 $O/loader.dis
```

No `diff` output after the first two lines means the instructions are the same and only the header differs. Any other difference means Bazel disassembled with another objdump; send the first lines of it. The audit and the inspection both passed on their own files, so this decides whether the two files are the same listing, not whether either passed.

## Safety items still open before a run

Each is the owner's to accept or close. Nothing here is a software guarantee.

| # | Item | State | What closes it |
| --- | --- | --- | --- |
| 1 | The first write to the TKE block on this console. Clearing bits 12 to 15 prevents every reset: no source or measurement says so | **unknown** | accept it, or ask for a shorter armed time (the image's limits are fixed; a change is a new build and a new verification) |
| 2 | A POWER hold ends an armed timer or a hung read | **unknown**, never rehearsed | accept it. The rehearsal that exists is a hold on a running hekate (screen dark in 3 to 4 s, RCM returned); an armed timer cannot be rehearsed without arming it |
| 3 | The way back from a bad landing: RCM with the jig and a hekate injection from the Mac | works from the owner's cold start (reported 2026-11-27); the once-more try with this card is the section above, not done | do it once on the day before the copy, with the same card, and write the time down |
| 4 | The card as it is now | file level list only | the read-only pre-check below writes the hash list; the owner may also keep a full image of the card (a read of the whole card; the owner's call) |
| 5 | The loader the Bazel link used after Homebrew LLVM was put on PATH | **closed** 2026-12-04: the aquery names Bazel's pinned LLVM tools | read only: `bazel aquery 'mnemonic("DiagLoaderLink", //boot:diag_t4a1)' --output=text \| grep -iE "clang\|lld\|objcopy\|objdump"` shows the tool paths of the action that made the kept package. It builds nothing |
| 6 | The `cmp` difference above | **closed** 2026-12-04: header line only | the two commands above |
| 7 | Console state on the day: battery charged, nothing on USB, hekate 6.5.5 by injection, Auto Boot off, fan free, a person holding the console, a phone for photographs, the case temperature noted before | procedure | the owner |
| 8 | Only one diagnostic entry in the menu | the pre-check lists the others | stash them with a hash check, as in the card section |
| 9 | The wording of the final approval | pending | it should name the commit `f85e53302`, the package hashes in `boot/diag/erista-t4a1-package-hashes.txt`, and the one run with no retry |

Keeping the verified package safe: Bazel's `bazel-out` directory changes with the next build, so copy the package once, now, to a place the next build does not touch, make it read only, and use that copy for the card.

```
cp -R "$PKG" ~/t4a1-verified-97931839f
chmod -R a-w ~/t4a1-verified-97931839f
cp "$O/loader.uboot.bin" ~/t4a1-verified-97931839f.loader.uboot.bin
python3 tools/package/diag_package_check.py --package ~/t4a1-verified-97931839f --loader ~/t4a1-verified-97931839f.loader.uboot.bin
```

The last line must say `IDENTICAL` again. From here on `PKG=~/t4a1-verified-97931839f` replaces `$O/package` in the card commands.

## Read only check of the card (no write to the card)

With the card in the Mac and mounted, before any approval:

```
python3 tools/package/card_precheck.py --card "/Volumes/NO NAME" --package ~/t4a1-verified-97931839f --before ~/t4a1-before.txt
```

It reads the card and the package and writes one file, `~/t4a1-before.txt` (the card's hash list, outside the card; a path on the card is refused). It reports:

- the package against the recorded hashes (exactly the four files, each hash equal);
- the card has `bootloader` and `switchroot`, `ios-diag-t4a1.ini` and `switchroot/ios-diag-t4a1` do not exist, and no ini names the entry (`T4A1R` is another name and is not a hit);
- `decide:` lines for other diagnostic entries and for any iOS entry (the card for this run must not boot iOS);
- free space against the package size plus 8 MiB;
- `the copy would add:` the four paths and nothing else.

`READY FOR THE OWNER` with exit 0 means nothing blocks the copy. `BLOCKED` lists why. A `decide:` line is not a block: the owner stashes that ini (hash checked) or accepts it. The same check is `rsync -rtvn --ignore-existing` in the card section below. Nothing in the pre-check, and nothing in this document, copies a file to the card.

## Mac record of `f517d4787` (owner, 2026-12-04 11:42 JST)

| Check | Result |
| --- | --- |
| `loader.dis` made from `loader.elf` against Bazel's | no difference after the first two lines; the lines that differ are the header with an absolute and a relative path. The `cmp` open item is closed |
| `bazel aquery` of `DiagLoaderLink` | `external/+llvm_tools+llvm/bin/ld.lld`, `llvm-objcopy` and `llvm-objdump`: the link uses Bazel's own pinned LLVM, not the Homebrew one on PATH. Open item 5 is closed (the aquery shows the tools of the action; it does not show that an earlier build used the same) |
| Package kept | `~/t4a1-verified-97931839f`, read only, `diag_package_check` `IDENTICAL`; no rebuild |
| `card_precheck.py` | `READY FOR THE OWNER`; 90 files on the card hashed; 233457909760 bytes free; package 1004734 bytes; the copy would add the four files only; 7 other diagnostic inis in the menu |

The 7 diagnostic inis are stashed after the final approval, with `tools/package/card_stash.py` (below). The card has not been written, and T4-A1 has not been run.

## Rehearsal record (owner, 2026-12-04 11:47 JST)

Done once on the console, with the card that will be used. Nothing of ours was started.

| Item | Result |
| --- | --- |
| Hekate started by RCM injection (first time) | 5 s to the menu |
| Case temperature at the start | 26.7 C |
| Nyx "More configs" | 7 diagnostic entries listed, none started |
| POWER hold, then RCM again | succeeded |
| Hekate started a second time | succeeded |
| Time of the second start | not measured |
| Case temperature after the recovery | not measured |
| T4-A1 | not started |

This shows the way back from a normal state, twice, with this card. It does not show a way back with an armed timer or a hung bus read (open item 2, **unknown**). The 5 s figure is one measurement. The rehearsal step list is kept below as it was planned.

## Remaining before the approval: the way back, tried once (planned steps)

The owner does this on the day before, with the card that will be used, and writes the times down. It writes nothing of ours and starts no image.

1. Console off. Enter RCM with the jig, inject hekate from the Mac, as for any earlier run. Auto Boot off.
2. Hekate's menu appears with the card in. Note the time from injection to the menu, and the case temperature.
3. Open Nyx "More configs" and see that the diagnostic entries are listed (7 now). Do not start one.
4. Hold POWER about 12 s in hekate, as in the earlier rehearsal (screen dark in 3 to 4 s, RCM again). Inject hekate again.
5. Power off the normal way.

Pass: hekate came back twice by this path with the same card, and the times are written down. This shows the way back from a normal state only. It does not show that a POWER hold ends an armed timer (open item 2).

## Run day, after the written final approval

Nothing here happens before that approval. A step that fails stops the list; nothing is retried on the console. `PKG=~/t4a1-verified-97931839f`, `CARD=/Volumes/"NO NAME"`, the repository root is the working directory.

**On the Mac, card in**

1. Pre-check again, fresh list: `python3 tools/package/card_precheck.py --card "$CARD" --package "$PKG" --before ~/t4a1-before.txt` must say `READY FOR THE OWNER`.
2. Stash plan, writes nothing: `python3 tools/package/card_stash.py stash --card "$CARD" --manifest ~/t4a1-stash.txt`. It must list exactly the 7 diagnostic inis and not `ios-diag-t4a1.ini`.
3. Stash: the same with `--apply`. It moves each ini into `$CARD/_ini_stash` and checks each hash after the move; the manifest stays in the home folder.
4. Copy dry run: `rsync -rtvn --ignore-existing "$PKG"/ "$CARD"/` lists the four paths and nothing else.
5. Copy: `rsync -rtv --ignore-existing "$PKG"/ "$CARD"/` then `sync`. Eject, re-insert.
6. Verify the card: `(cd "$CARD" && shasum -a 256 -c ~/t4a1-pkg.txt)` prints four `OK`; `(cd "$CARD" && find bootloader switchroot _ini_stash -type f | sort | xargs shasum -a 256) > ~/t4a1-after.txt`; then compare hashes, not paths (the stash moves 7 inis, so paths differ): `ERISTA_T4A1_APPROVAL.md` has the `comm` commands; no old hash may be missing and exactly four hashes are new.
7. Eject the card the normal way.

**On the console** (the owner, a person holding it, a phone for photographs)

8. Console state as in open item 7: charged, nothing on USB, fan free, case temperature noted.
9. Inject hekate, Auto Boot off, menu shows one diagnostic entry, `iOS Diag T4A1`. If it shows any other, stop and power off.
10. Photograph ready, hand near POWER. Select the entry once.
11. Watch for the stop conditions in the table below. Normal: nine lines (the model screen above, with the console's numbers), `RESET IN 15 S`, about 15 s, then hekate's menu.
12. Photograph the full screen before the reset if it is possible, and the menu after. Note the time to the menu and the case temperature. Power off the normal way. Do not select the entry again.

**Afterwards on the Mac**

13. Transcribe the nine lines to `screen.txt` and run `python3 tools/package/t4a1_screen.py screen.txt`. `verdict=CLEAN_PASS` with exit 0 is the pass; anything else is reported with the photograph, no rerun.
14. Card back: `python3 tools/package/card_stash.py restore --card "$CARD" --manifest ~/t4a1-stash.txt` (plan), then with `--apply`. Repeat the after list and check that every file of `~/t4a1-before.txt` is present with the same hash, plus the four T4-A1 files. The four may stay or be removed by the owner; this document removes nothing.
15. Write `boot/diag/erista-t4a1-run1.txt` in the style of `erista-t4r-run1.txt`: `result`, `run_date`, the commit and package hashes, temperatures before and after, the time to hekate's menu, `manual_power_hold_needed`, `returned_to_hekate_by_itself`, the screen lines as drawn, the `t4a1_screen.py` record, and what was not measured.

Pass for the run: `CLEAN_PASS`, hekate back by itself, no manual hold, case temperature under the owner's limit, the card restored with every old hash intact. A pass shows that timer 5 and WDT0 count with no action bit set and stop when asked. It does not show that the bits clear means no reset in general, and it does not open any later step.

## The card

Every step before the copy only reads. The copy waits for the written final approval. The owner's card must hold no root partition for XNU and no `ios.ini` for this run.

```
O=$PWD/bazel-out/darwin_arm64-fastbuild/bin/boot/diag_t4a1
PKG=$O/package
CARD=/Volumes/"NO NAME"
(cd "$CARD" && find bootloader switchroot -type f | sort | xargs shasum -a 256) > ~/t4a1-before.txt
ls "$CARD"/bootloader/ini/ios-diag-t4a1.ini "$CARD"/switchroot/ios-diag-t4a1 2>&1     # both must not exist
grep -ril "diag-t4a1\|diag t4a1" "$CARD"/bootloader/ini                               # must print nothing
rsync -rtvn --ignore-existing "$PKG"/ "$CARD"/                                         # dry run: exactly the four paths
```

If the T4-A1-R entry or any other diagnostic ini shows in hekate's menu, the owner moves it into `"$CARD"/_ini_stash` (outside `bootloader`), checks the moved files by hash against `~/t4a1-before.txt` and puts them back afterwards. After approval:

```
rsync -rtv --ignore-existing "$PKG"/ "$CARD"/
sync
(cd "$CARD" && shasum -a 256 -c ~/t4a1-pkg.txt)
(cd "$CARD" && find bootloader switchroot _ini_stash -type f 2>/dev/null | sort | xargs shasum -a 256) > ~/t4a1-after.txt
diff ~/t4a1-before.txt ~/t4a1-after.txt | grep -c '^<'      # 0 only when no ini was stashed; with a stash use the hash comparison in ERISTA_T4A1_APPROVAL.md
```

The `-c` check prints four `OK`; the diff against the before list shows exactly the four added hashes and no change to an old line. Eject, re-insert, and check the menu: one new entry, `iOS Diag T4A1`.

## Starting it

Console state: Erista HAC-001, hekate 6.5.5 started by payload injection, Nyx "More configs", Auto Boot off, battery charged, nothing on USB, both Joy-Con attached or detached as for T4-R (not a condition here: no rail is switched), fan free, the person holding the console with a free finger on POWER, a phone ready for photographs. Note the case temperature before. Select the entry once. Do not start any other diagnostic in the same sitting.

## What the screen shows

Normal (**model**: the lines the real loader logic draws on a model console, `boot/diag/t4a1-expected-screen.txt`; the console's numbers will differ in the read counts, the CNTPCT figure and the calibration; the structure and the words do not):

```
T4A1 START. TIMER 5 AND WDT0. COUNTER ONLY. NO EXPIRY ACTION BIT
1 CLOCKS. 1920 READS. TMRUS 10000 US. CNTPCT 10000 US. WAIT CAP 384000
2 BEFORE. TMR7 00000000 TMR5 00000000 CONFIG 00000000 STATUS 00000000
3 PTV. TMR5 PTV SENT. READBACK C003D090 OK
4 CONFIG. WDT0 CONFIG SENT. READBACK 00000785 OK
5 START. SENT. THE COUNTER RUNS. PTV AND CONFIG READ BACK AS WRITTEN
6 CONFIRM. STATUS 00000781 TO 00000761. COUNT 120 TO 118. TMRUS 500000 US. CNTPCT 499994 US. READS 95999
7 STOP. PTV 00000000 STATUS 00000000. STOPPED AND CONFIRMED BY READ
RESULT PASS: STATUS COUNT FELL ACROSS THE INTERVAL. STOP 0000. WRITES 6. READS 97933
```

Then the loader's `RESET IN 15 S` line and, after 15 s, hekate's menu. The whole run before the 15 s is a few seconds. Count 120 falls by about 2 in 0.5 s (two 0.25 s ticks); on the console the CNTPCT figure and read counts come from its own rates (T4-A1-R measured 2.6 to 3.5 us per read).

Judge the photograph: transcribe the nine lines to a text file and run

```
python3 tools/package/t4a1_screen.py screen.txt
```

It prints a run record (`verdict=CLEAN_PASS` or `NOT_CLEAN` with each problem) and exits 0 only for a clean pass. It reads words, so the transcription is the owner's to check against the photograph.

## Stop conditions and recovery

The person acts without waiting for the owner's reply.

| Seen | Meaning | Do |
| --- | --- | --- |
| No new line for 30 s | a bus read may have hung; the timer may be armed | hold POWER for 12 s or more (Nintendo's figure for an unresponsive console), keep holding past the moment the screen goes dark |
| A red `STOP NOT CONFIRMED` or `7 STOP ... NOT IDLE ... HOLD POWER` | the stop writes did not read idle; the timer may still count; the loader halts and does not reset | hold POWER as above, no photograph before the console is off |
| The console resets or goes dark by itself during the run | a reset inside the armed 5 s: a hardware finding, not an expected outcome | do not retry; wait one minute; RCM with the jig and inject hekate; photograph whatever is on the screen; write down where it landed (hekate, stock, dark) |
| An exception line | an unexpected fault | do not rerun; photograph it (the loader stops the timer first, then draws) |
| `NO PASS` with a stop code | the check failed and the timer was stopped and read idle | photograph, do not rerun, send the photograph |
| Hekate does not come back 60 s after `RESET IN 15 S` | the PSCI path did not return | hold POWER, then RCM and hekate from the Mac |

After any recovery: one minute off, then RCM with the jig and a hekate injection from the Mac. If hekate does not come back, do not retry the run; charge through the dock and keep the console off. A POWER hold with an armed timer has never been rehearsed (**unknown**); the plan is the best one known, not a guaranteed exit.

After the run, whatever the result: put the stashed inis back, repeat the `~/t4a1-after.txt` command and check it against `~/t4a1-before.txt` plus the four lines, and write the run record (`boot/diag/erista-t4a1-run1.txt`, in the style of `erista-t4r-run1.txt`, with the temperatures, the time to hekate's menu and the photograph's reading).

## The screen judge and the model scenarios

- `tools/package/t4a1_screen.py`: pure parser and judge, tested against the screen the real loader code draws for a pass, a count that stays flat (stop `0B07`) and a stop that does not take (stop `0B0B`, `HOLD POWER`), and twelve tampered copies of the normal screen.
- `tools/emu/wdtmodel`: the WDT model now runs T4-A1's own arm and stop (nothing fires, **model**), shows that a DISABLE without the unlock is ignored, and that a heartbeat-style reset-enabled arm is released for good by UNLOCK, DISABLE, PTV 0 before the fourth expiry, including after the interrupt and after three expiries. A bare disable leaves the interrupt asserted; START first clears it. These are properties of the model, not of the console.

## Open

- Whether clearing bits 12 to 15 prevents every reset on this console.
- Whether a POWER hold ends an armed timer or a hung read.
- Whether the WDT0 count stays at its last value after DISABLE on every run (one run read `00000740`: count 116, inactive).
- Which registers keep their values across the PSCI reset that returns to hekate (the before-check of any later run reads them).

## Final approval

Final approval (owner, 2026-12-04 11:51 JST): T4-A1 once on the 2017 Erista HAC-001. Binary from `97931839f`, audit `f85e53302`, hashes in `boot/diag/erista-t4a1-package-hashes.txt`, package `~/t4a1-verified-97931839f`, procedure `85931ecda` (`ERISTA_T4A1_APPROVAL.md`). No rebuild, one run, no retry after an abnormal result. Scope is T4-A1 only; T3, T4 and XNU stay unapproved. The owner accepts that a POWER hold with an armed timer, the reset behaviour and the registers after the PSCI reset are unverified. The package hashes are checked again before the card is written; on any abnormal result the run stops and recovery and cause analysis come first. The card is written and the run is done by the owner on the Mac and the console; nothing has been run yet when this was recorded.

## Run result (owner, 2026-12-04 12:14 JST)

T4-A1 run result (owner's text report, 2026-12-04 12:14 JST; written here, host tests only): one run, no retry. BOARD ERISTA, EL1 STATE PASS, BOOT=0, RESULT PASS, PTV readback C003D090, CONFIG readback 00000785, STATUS 00000771 to 00000751, COUNT 119 to 117, TMRUS 500007 US, CNTPCT 500000 US, stopped and confirmed by read, STOP 0000, WRITES 6, READS 69067, back in hekate by itself with no POWER hold, 31.5 C after. Card: 90 old files matched, 7 of 7 inis stashed, package 4 of 4 OK, 0 missing, 4 added. The photograph did not reach the author, so the nine lines are not transcribed and `t4a1_screen.py` has given no verdict (a draft from the report alone is NOT_CLEAN: rows 1, 2 and the row 7 words are not reported). The card restore result is not reported. `t4a1_screen.py` now flags a row 7 without PTV and STATUS words (new tamper in the test, 6 tests pass; it passed silently before). Run record `boot/diag/erista-t4a1-run1.txt` holds only the reported values. This is not a WDT reset result and not an XNU result: no expiry was exercised. `ERISTA_T3_B_PREP.md` lists what step B has and lacks. No new MMIO step or device run is approved. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel.

## Formal completion (owner, 2026-12-04 12:22 JST)

T4-A1 formally complete (owner, 2026-12-04 12:22 JST; written here, host tests only): the owner's Mac judge gave `verdict=CLEAN_PASS`, exit 0, from the photograph. The card restore finished: 7 restored and verified, verify exit 0, 90 of 90 files equal by SHA-256 at the original paths, `_ini_stash` removed; card 32.0 GB (31952207872 bytes), FAT32, `/dev/disk14s1`, `/Volumes/NO NAME`. Once a storage of another size was recognised and the restore failed; after the right card was recognised it worked; the cause is not determined (an open note, nothing was written to the wrong device as far as reported). `boot/diag/erista-t4a1-run1.txt` is now `result=CLEAN_PASS`. The nine screen lines were not sent to the author, so the full screen is not a fixture; the reported measured fields are in `boot/diag/erista-t4a1-measured-fields.txt` and `t4a1_screen_test` substitutes them into the model screen (the other fields stay the model's) and requires a clean pass, and a flat count to fail (7 tests pass). What the pass shows: timer 5 and WDT0 count with no action bit set and stop when asked, with six writes. What it does not show: a WDT reset, bits 12 to 15 clear preventing every reset, a POWER hold with an armed timer, the registers after the PSCI reset, any XNU result; all stay unverified. Step B prep (`ERISTA_T3_B_PREP.md`, corrected: the TMP451 read is already measured in T2): two new `SwitchFan` host tests (the T2 raw words decode to 34312 and 31937 mC; a warming and failing sequence through `switch_fan_decide`), 11 tests pass, one mutant killed. No new device operation is approved, the T3 HOLD stands. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (the new BUILD data entry is unbuilt).

## The screen as measured (owner, 2026-12-04 12:31 JST)

T4-A1 screen transcribed (owner, 2026-12-04 12:31 JST; written here, host tests only): the nine lines are stored as `boot/diag/erista-t4a1-run1-screen.txt` and `t4a1_screen.py` gives `CLEAN_PASS`, exit 0, on them here as on the owner's Mac. The earlier measured-fields file is removed; `t4a1_screen_test` now judges the real screen (exact record values) and requires a failure for each of six turned facts (flat count, expiry counted at the stop, stop still active, status not active, seven writes, short interval; 8 tests pass). The turn 'expiry counted at the stop' found a gap: the judge did not look at the expiry count in the stop row's STATUS. It does now (`an expiry was counted by the time of the stop`). New observation: the stop row reads STATUS `00000740`, not the `00000000` the model draws; bit 0 is clear and the expiry count (bits 12 and 13) is zero, so the judge passes it, but what bits 6, 8, 9 and 10 mean is not known and the model does not reproduce them. Other measured values: clock calibration 10002 us on both clocks (2452 reads in 10 ms), row 6 reads 66601, before-arm words all zero. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (the BUILD data entry now names the screen file).

## Mac check of the record, and the STATUS word (2026-12-04 12:35 JST)

Step B host work and WDT design (owner request 2026-12-04 12:35 JST; host tests only, no device operation). The Mac ran `dad6d20d6`: `Executed 1 out of 2 tests: 2 tests pass` (one test cached), recorded; T4-A1 verification is complete. New: `kits/SwitchFan/SwitchFanControl.h` (the loop from TMP451 bytes to a duty; fail-safe for busy, open, extended range, exactly 0 C, a drop over the owner's limit, a stale reading, a clock that went back, and a run of bad reads that asks for the stop path; 10 tests, 5 mutants killed, 1 equivalent survivor) and `kits/SwitchFan/SwitchFanAllowlist.h` (the T2 and T3 union: 31 addresses, 8 writable, each write limited to the words the sources name; 8 host tests with 7 mutants killed, plus `allowlist_sources_test.py`, 4 tests with 5 mutants killed, against `t2_regs.c`, `t3_regs.c` and `t3.h`). Limits are parameters with no default. No loader uses them yet. STATUS `00000740` is explained by the layout the loader and Linux's `tegra_wdt.c` share: count 116 (`0x74`), inactive, no expiry; the counter kept its value after DISABLE, from one run; the earlier note that bits 6, 8, 9 and 10 were unknown was wrong and is removed. `t4a1_screen.py` records `stop_count` and refuses a stop count above the interval's last count (8 tests pass). No model change: the QEMU model checks only `enabled` after the stop, and the screen driver's zero is its own simplification. `ERISTA_WDT_EXPIRY_DESIGN.md`: steps C1 (T4-A1 with CONFIG `0x8785`, stopped after 0.5 s), C2 (wait for the expiry, record the landing place) and C3 (a hang the timer must break), each with its risk, recovery and pass condition; the 120 s reset time is arithmetic, not observed. `ERISTA_T3_B_PREP.md` lists what is built and the proposed device order (T3-R reads only, a temperature loop, then T3 after the WDT answer, then curve control). Nothing is approved: the T3 HOLD stands, no WDT forced reset, no XNU. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (the three new BUILD targets are unbuilt).

## Step C1 preparation (2026-12-04 12:43 JST)

Step B and C host work, second round (owner request 2026-12-04 12:43 JST; host tests only, no device operation, nothing approved). (1) Temperature loop: `boot/diag/t2/t2_loop.c` runs T2's real sequence and feeds `SwitchFanControl.h`; 9 tests over T2's model and a scripted bus (steady curve, open diode, no finish, no acknowledge, wrong ID, drop glitch, rise to the limit, failures after the first bytes, sensor out of shutdown), 4 of 5 hand mutants killed, the fifth equivalent. `SwitchFanControl.h` gained `switch_fan_control_fail` (11 tests, a saturation mutant killed). (2) Allowlist audit: the union against T2's and T3's own allowlists over about 260 thousand values per register (3 tests; mutants killed); a source test that raw device pointers exist only in `diag.c` and the `*_access.c` files and that the T2 and T3 gates ask the allowlist first (4 tests, two mutants killed). Object-level audit of a real image stays the Mac's. (3) C1: `tools/package/t4a2_patch.py` (CONFIG `0x8785`, the guard, two texts; T4-A1's files untouched) and `t4a2_patch_test.py` (8 tests: clean pass by `t4a1_screen.py --c1`, armed under 5 s and 100 s or more before the model's reset, a failed stop halts with HOLD POWER and the timer still far from its reset, flat count ends stopped, the allowlist takes `0x8785` and no other word; 4 mutants, one weakened-assert mutant killed by a text test). The screen driver has a model reset clock (`meta` mode). Not done: the build rule, the Mac audit of a C1 image, the `diag_images` check that T4-A1's hash is unchanged, the WDT model scenario (QEMU source absent here). (4) T3-R: it was run on 2026-11-27 (`ERISTA_T3R_RESULT.md`); the earlier line that it still needed approval was wrong. Its measured values are the ones T3's state check wants; a rerun would add only the two CAR words and `PMC_PWR_DET_VAL` (a mismatch there stops T3 with `0A05` before any write). No second run is needed. (5) `ERISTA_WDT_EXPIRY_DESIGN.md`: steps C1, C2 (fallback after a cap, so a missing reset is a finding), C2b (CPU parked), T3-W (watchdog armed around the rail-on window), the dependencies, and why C3 is not a deliberate bus hang (safer evidence first; a hang only if the owner asks after C2 and C2b). The T3 HOLD, no WDT write, no XNU, no SD card write stand. Not verified here: kernel builds, Mac hashes, emulator runs, Bazel (six new BUILD targets are unbuilt).
