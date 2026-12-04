# T2-L: preparing the real-device run

Nothing here is approved. T2-L (`//boot:diag_t2l`, entry `iOS Diag T2L`) has never run on a device. T3 stays on HOLD. This page lists what the owner has to decide, what the numbers can rest on, and what happens after the numbers are set.

## What it measures

T2's TMP451 path, repeated. Each pass is T2's one-shot: write pointer `0F`, wait for BUSY to clear, read the remote (SoC diode) and local (board) registers, check the sensor is back in shutdown. The loop feeds the remote reading to `SwitchFanControl.h` and shows the duty the curve would ask. It writes no fan, PWM or rail register: the register table and allowlist are T2's own, and the object audit equals T2's. The remote reading is the one `ERISTA_THERMAL_DESIGN.md` calls the SoC temperature (hekate's name for register `0x01`, offsets read `00.00`).

What a clean run adds to T2: readings over time, the length of a pass, the length of the run (the screen records both for the first time), and whether repeated one-shots stay clean. It does not show a fan turning, a tach edge, or any load on the SoC. The loader sits idle with the display on, so the readings will mostly show a console at rest. The duty line will read 0 unless the console starts at 42 C or more.

## What the limits can rest on

| Fact | Source |
| --- | --- |
| Start, case, Nyx: 26.7 to 35.6 C across earlier runs; T2 remote 34.3125 C, local 31.9375 C | `erista-t4a1-run1.txt`, `erista-t2-run1.txt` |
| Rise across hekate, Nyx and the whole T2 run: +1.1 C, peak not recorded | `ERISTA_T2_RESULT.md` |
| TMP451 standard range 0 to 127 C; 62.5 mC steps | datasheet, `ERISTA_THERMAL_DESIGN.md` |
| Nyx fan table steps at 42, 47 and 52 C (duty 51, 76, 102) | `SwitchFan.h` |
| Linux DTB for this board: passive 89 C, hot 98.5 C, critical 102.5 C. These are SOC_THERM sensors, not the TMP451 remote, and not armed under U-Boot | `ERISTA_THERMAL.md` |
| Fan off, 5 V rail off, no protection assumed. The D1 stop rule used 122 s as the worst case | `ERISTA_THERMAL.md` |
| How fast this loader heats the console: not measured | |

The stop limit has no hardware meaning here. The image only ends the run early and returns to hekate; nothing is switched off because nothing was switched on. It is a tripwire for an unexpected rise, so it should sit well above a warm start and well under the Linux passive trip.

## Candidates

The owner sets the numbers. The three sets below are sized by the table above and are not recommendations about safety.

| Parameter | A, short | B, one minute | C, two and a half minutes |
| --- | --- | --- | --- |
| `STOP_MILLICELSIUS` | 50000 | 60000 | 70000 |
| `PASSES` | 10 | 30 | 75 |
| `PERIOD_US` | 1000000 | 2000000 | 2000000 |
| `MAX_RUNTIME_US` | 20000000 | 90000000 | 200000000 |
| `STALE_MS` | 3000 | 6000 | 6000 |
| `MAX_DROP_MILLICELSIUS` | 15000 | 15000 | 15000 |
| `MAX_BAD_READS` | 3 | 3 | 3 |
| Planned length | about 10 s | about 60 s | about 150 s |

How each was chosen:

- Stop limit: A is 15 C over the T2 remote reading, B and C leave room for a warm start. All are far below the Linux passive trip. A run that never reads over 42 C cannot show a duty step; B and C do not change that.
- Period: 1 s is slow against the 31 ms conversion and gives about 10 readings in A. 2 s halves the I2C traffic for the longer runs. The checker refuses a period under 100 ms, the one-shot's own bound.
- Stale age: more than one period plus a conversion, or a healthy loop reads as stale (`t2l_params.py` enforces this).
- Time cap: `PASSES x PERIOD_US` plus slack. It is checked before each pass, so a run can overshoot by at most one pass. A pass is bounded by the 100 ms conversion bound plus its transfers; its real length is unmeasured and the first run records it.
- Drop and bad reads: a 15 C fall between reads is not physical for a die at rest, so it is treated as a glitch. Three bad reads in a row end the run.

A is the smallest step from T2: ten one-shots instead of one.

## Abort conditions

| Condition | What ends the run | Screen |
| --- | --- | --- |
| Reading at or over the stop limit | the control asks for the stop path; the loop ends | `T2L STOPPED CODE 0C01` |
| Bad reads in a row reach the limit | same | `0C01` |
| No pass gave a reading | `0C02` | red |
| Time cap reached before the last pass | `0C03` | red |
| Any T2 prelude or bus code (clock off, no ACK, busy, timeout) | `hw.stop`, the loop ends, no retry | the T2 code |
| A stall with nothing on the screen | the person holds POWER at once, as for every diagnostic | none |

The loader then takes the same exit as T2 (`RESET IN 15 S`, PSCI reset back to hekate). T2 returned that way every time. No automatic retry.

Conditions for the person, to be set with the approval: the highest Nyx case temperature to start from, a rest time between runs, and one run per approval.

## What the run needs approval for

T2's approval covered one sensor write and the divisor write. T2-L writes the one-shot once per pass, so N writes, which is a new operation. The divisor write is the same as T2's (`00FF0001`, not restored; hekate worked afterwards). The write list, the allowlist and the object audit are the ones T2 had.

## After the owner sets the numbers

1. Edit `boot/diag/t2l_params.bzl` and set `T2L_PARAMS_STATUS = "OWNER_SET"`.
2. `python3 tools/package/t2l_params.py --require-owner-set` must exit 0.
3. On the Mac: `python3 tools/package/derived_check.py --out ~/derived-check`, then the commands of `ERISTA_C1_MAC_CHECK.md` step 3 (`bazel build //boot:diag_t2l` and the object audit).
4. Record the package hashes in a new file beside `erista-t4a1-package-hashes.txt` and check the package with `diag_package_check.py --entry ios-diag-t2l --title "iOS Diag T2L" --ident iDiagT2L --loader bazel-bin/boot/diag_t2l/loader.uboot.bin --package bazel-bin/boot/diag_t2l/package`.
5. A written approval with the operation, the risk, the recovery and the pass condition, then the card steps. None of this is done.
6. Judge the transcribed screen: `python3 tools/package/t2l_screen.py screen.txt`. The tool checks the limits and the plan against the parameters file, so a screen from another build fails.

The parameters file holds candidate A (50000 mC, 10 passes, 1 s, 20 s, stale 3 s, drop 15000 mC, 3 bad reads), which the owner named the adoption candidate. The status is still `PLACEHOLDER`: the owner sets `OWNER_SET` and approves a run. Linux hash with candidate A: `550b2fe0…3008` (`boot/diag/erista-t2l-image-hash.txt`).

After `OWNER_SET`, `tools/package/mac_all.sh` on the Mac does steps 2 to 4 in one run.

## Result

Candidate A ran once on 2026-12-04 and ended clean (`erista-t2l-run-record.txt`). The C2 heat budget passed, so candidate B was not run.
