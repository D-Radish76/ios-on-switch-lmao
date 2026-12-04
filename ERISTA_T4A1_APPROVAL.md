# T4-A1 final approval sheet

The owner approved one run on 2026-12-04 11:51 JST (see the end of `ERISTA_T4A1_PREP.md`). Nothing below has been done when this was written.

## What is approved when the owner signs

| Item | Value |
| --- | --- |
| Binary built from | `97931839f` |
| Final audit commit | `f85e53302` |
| Package hashes | `boot/diag/erista-t4a1-package-hashes.txt` (4 files, `loader.uboot.bin` for reference) |
| Package kept at | `~/t4a1-verified-97931839f`, read only, not rebuilt |
| Runs | one, no retry on any abnormal result |
| Card writes | the 4 package files, and moving the 7 other diagnostic inis to `_ini_stash` and back |

Suggested wording: "Write the package of `97931839f` (audit `f85e53302`, hashes in `boot/diag/erista-t4a1-package-hashes.txt`) to the card and run T4-A1 once on the Erista. No retry after an abnormal result. Unmeasured items stay as listed in `ERISTA_T4A1_APPROVAL.md`."

## Measured, unmeasured, and how each is handled

| Item | State | Handling |
| --- | --- | --- |
| Way back from a normal state | measured twice (11:47 JST rehearsal, 5 s to the menu, 26.7 C start) | relied on |
| Time of the second start, temperature after | not measured | not needed for the run; write them on run day |
| Way back with an armed timer or a hung read | **unknown**, never rehearsed | accepted risk: the timer has no expiry action bits, and the screen has a 30 s stop rule; the recovery is a POWER hold of 12 s or more, then RCM |
| Whether clearing bits 12 to 15 prevents every reset | **unknown** | the run itself is the test; a reset is a finding, no retry |
| Where the console lands after a WDT0 reset | **unknown** | recorded only if it happens |
| Registers kept across the PSCI reset | **unknown** | not read by T4-A1 |
| Kernel builds, emulator runs, Bazel on the new tools | not verified in the sandbox | the Mac verified the package; the card tools ran as host tests only |

A pass shows that timer 5 and WDT0 count with no action bit set and stop when asked. It opens no later step.

## Commands, from the card to the end of the test

Run from the repository root on the Mac, card in.

```
PKG=~/t4a1-verified-97931839f
CARD=/Volumes/"NO NAME"
```

**1. The package is still the verified one**

```
python3 tools/package/diag_package_check.py --package "$PKG" --loader ~/t4a1-verified-97931839f.loader.uboot.bin   # IDENTICAL
(cd "$PKG" && find . -type f | sort | xargs shasum -a 256) | tee ~/t4a1-pkg.txt
grep -v '^#' boot/diag/erista-t4a1-package-hashes.txt | grep -v loader.uboot.bin | awk '{print $1}' | sort > ~/t4a1-rec.h
awk '{print $1}' ~/t4a1-pkg.txt | sort | diff - ~/t4a1-rec.h && echo PACKAGE HASHES MATCH
```

**2. Card pre-check, then stash (plan first)**

```
python3 tools/package/card_precheck.py --card "$CARD" --package "$PKG" --before ~/t4a1-before.txt   # READY FOR THE OWNER
python3 tools/package/card_stash.py stash --card "$CARD" --manifest ~/t4a1-stash.txt                # plan: 7 inis, not ios-diag-t4a1.ini
python3 tools/package/card_stash.py stash --card "$CARD" --manifest ~/t4a1-stash.txt --apply
```

**3. Copy and check**

```
rsync -rtvn --ignore-existing "$PKG"/ "$CARD"/       # dry run: the 4 paths only
rsync -rtv  --ignore-existing "$PKG"/ "$CARD"/
sync
(cd "$CARD" && shasum -a 256 -c ~/t4a1-pkg.txt)       # 4 x OK
(cd "$CARD" && find bootloader switchroot _ini_stash -type f | sort | xargs shasum -a 256) > ~/t4a1-after.txt
awk '{print $1}' ~/t4a1-before.txt | sort > ~/b.h
awk '{print $1}' ~/t4a1-after.txt  | sort > ~/a.h
comm -23 ~/b.h ~/a.h | wc -l      # 0: no old hash is missing
comm -13 ~/b.h ~/a.h | wc -l      # 4: the package files only
```

Eject the card the normal way.

**4. On the console (a person holding it, phone ready, charged, nothing on USB, fan free)**

Note the case temperature. Inject hekate by RCM, Auto Boot off. The menu must show one diagnostic entry, `iOS Diag T4A1`; if not, power off and stop. Select it once. Normal: nine lines, `RESET IN 15 S`, about 15 s, hekate's menu. Photograph the screen and the menu, note the time to the menu and the case temperature, power off the normal way. Do not select it again.

Stop at once, no retry, on: no new line for 30 s, a red STOP line, the console going dark or resetting by itself, an exception line, or no hekate 60 s after `RESET IN 15 S`. Recovery is in `ERISTA_T4A1_PREP.md` (stop conditions).

**5. Judge and put the card back**

```
python3 tools/package/t4a1_screen.py screen.txt        # screen.txt: the nine lines transcribed; CLEAN_PASS, exit 0
python3 tools/package/card_stash.py restore --card "$CARD" --manifest ~/t4a1-stash.txt           # plan
python3 tools/package/card_stash.py restore --card "$CARD" --manifest ~/t4a1-stash.txt --apply
(cd "$CARD" && find bootloader switchroot -type f | sort | xargs shasum -a 256) > ~/t4a1-final.txt
awk '{print $1}' ~/t4a1-final.txt | sort > ~/f.h
comm -23 ~/b.h ~/f.h | wc -l      # 0: every old file is back with its hash
```

Then write `boot/diag/erista-t4a1-run1.txt` (fields in `ERISTA_T4A1_PREP.md`, step 15).
