# Erista: the three diagnostic runs, T2-L, C1, C2

Nothing here is approved. Each run needs its own written approval (operation, risk, recovery, pass condition). `boot` stays 0 and no run opens the next one. Order: T2-L, C1, C2, one run each, no retry after an abnormal result.

## What is built

| Run | Target and entry | Mac hashes | State |
| --- | --- | --- | --- |
| T2-L | `//boot:diag_t2l`, `ios-diag-t2l`, `iOS Diag T2L`, `iDiagT2L` | `erista-t2l-mac-hashes.txt` (candidate A, placeholder status) | Mac build, audit and package check passed. The status flag is not part of the image, so setting `OWNER_SET` leaves the hashes as they are |
| C1 | `//boot:diag_t4a2`, `ios-diag-t4a2`, `iOS Diag T4A2`, `iDiagA2` | `erista-t4a2-package-hashes-mac.txt` | Mac build, audit, package check and tests passed |
| C2 | `//boot:diag_t4a3`, `ios-diag-t4a3`, `iOS Diag T4A3`, `iDiagA3` | none yet (Linux `6473e00b…ee31`) | the Mac has not built it: `tools/package/mac_all.sh` does |

## Card procedure, the same for all three

The T4-A1 procedure (`ERISTA_T4A1_RUN.md`, card section) with `t4a1` replaced by the run's entry name: photograph and list the card, move the other diagnostic inis to `_ini_stash`, copy the four package files, run once, restore the inis, compare with the first list. The package of `97931839f` at `~/t4a1-verified-97931839f` is not touched. Before copying, compare the package files with the hashes above. Write the temperature at the start (Nyx) and the time of day, and photograph the screen at every new line.

Recovery for every run: no new line for 30 s, a red line, or a dark warm console: hold POWER at least 12 s, wait a minute, enter RCM and load hekate. Whether a POWER hold ends an armed timer was never rehearsed.

## T2-L

| | |
| --- | --- |
| Operation | T2's TMP451 one-shot, 10 times, one per second, at most 20 s. No fan, PWM or rail write |
| New MMIO | the one-shot sensor write is repeated (T2 sent it once). Allowlist and object audit equal T2's |
| Risk | the I2C divisor write of T2 (`00FF0001`, not restored; hekate worked afterwards); the same prelude |
| Stops itself at | a reading of 50 C or more (`0C01`), 3 bad reads in a row (`0C01`), no reading (`0C02`), 20 s (`0C03`), any T2 bus code |
| Pass | `python3 tools/package/t2l_screen.py screen.txt` exits 0 on the transcribed screen |
| Owner sets first | `T2L_PARAMS_STATUS = "OWNER_SET"` in `boot/diag/t2l_params.bzl` (candidate A is in the file), the start temperature limit and the rest time, then `python3 tools/package/t2l_params.py --require-owner-set` |
| Gives C2 | the record that `wdt_wait_budget.py` needs |

## C1

| | |
| --- | --- |
| Operation | T4-A1's six writes with CONFIG `0x00008785` (timer 5, period 120, the PMC reset bit), counted for 0.5 s, then the stop sequence |
| New MMIO | one new CONFIG word |
| Risk | the stop fails with the reset armed: the console resets at about 120 s (derived, not observed). The loader halts with HOLD POWER and does not reset itself, so the person has the time |
| Recovery | hold POWER at once on a red line; whether the console lands in hekate, RCM, stock or dark after a reset is unknown (`ERISTA_T4A_RESET_PATH.md`) |
| Pass | `python3 tools/package/t4a1_screen.py screen.txt --c1`: the count fell, the stop read back idle, the timer is stopped |
| Mac | done; a rerun of `mac_all.sh` is enough |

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
| Needs first | a clean T2-L record accepted by `python3 tools/package/wdt_wait_budget.py --record t2l-record.txt --wait-s 55 --limit-c LIMIT --margin M --min-observation-ratio R` (limit, margin and ratio are the owner's), a clean C1, and the Mac build of `diag_t4a3` |

## What the owner decides, in one list

1. T2-L: `OWNER_SET` (candidate A or other values), start temperature limit, rest time, written run approval.
2. C1: written run approval.
3. C2: the three numbers of the heat budget, the acceptance of the landing risk, written run approval.
4. For each: who is at the console and how the way back is rehearsed.

T3-W waits for C2's landing result: `t3w.c` and the T3 hooks under `SWITCH_DIAG_T3W` exist, and the one fact they still need is whether a reset was seen.
