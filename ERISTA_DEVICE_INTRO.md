# Erista: from the emulator lock screen to a first device run

Scope (owner, 2026-12-04 11:00 JST): this project targets the 2017 Erista only. The OLED belongs to another developer. OLED regression runs and OLED touch or QMP work are out of scope, and OLED behaviour is not a condition of the Erista work. OLED code is not changed on purpose; where a shared file changes (the Bluetooth policy), the OLED result follows from the predicate's truth table and is not run.

Written 2026-12-04 from the existing documents and the Mac's reports. Planning only. Nothing here approves a run, a card write, a PMIC or watchdog operation or a feature bit. `boot` stays 0, the feature mask stays 0, T3 and T4 are not waived.

Marks: **measured** (a run on this console or the emulator), **read** (found in a source, not run), **design** (written, not built), **unknown**.

## 1. What the emulator showed, and what it did not

Measured on the emulator, `--board=erista`, Mac, commit `d52b80e66`, bootargs `switch-no-gpu` only: SpringBoard at 11.17 s, backboardd 21.205 s, 35246 display-active swaps (best 59.9 per second), SpringBoard resumed at 484.183 s, System Boot Complete at 493.3 s, pixels direct, 775 colours in the GUI candidate frame, no restart. The pinned run with `switch-no-bt` had 491.8 s. Bazel passed 16 of 16. The log line that says Bluetooth was disabled by the board, and the screenshot, are still to be checked.

That is the unknown board path: the emulator's Erista kernel does not resolve to the Erista row. The Erista row has `boot` 0 and no features.

| Area | Emulator | Device | Gap |
| --- | --- | --- | --- |
| Board identity | unknown board (loader word, registers and tree disagree) | Erista row if HIDREV major 1, ODM4 and the compatible list agree | **unknown** whether the real console resolves to the row; the registers were read on hardware (`ERISTA_T1R_RESULT.md`), the kernel's resolution was not |
| `boot` | the emulator refuses `boot` 1 | 0 | the Erista row boots nothing until the owner sets 1 |
| Clock | instruction-counted | real; A57 clock and voltage at handoff **unknown** (`ERISTA_FIRST_XNU_REMAINING.md` C1) | timeouts and the 491 s Boot Complete will differ |
| Display | a framebuffer the emulator scans out | hekate's scanout of the Erista panel; the kernel has no Erista panel driver (**read**) | biggest gap for a lock screen |
| SD | emulated SDMMC | SDMMC1 read by U-Boot only (D1-min); XNU's own driver and the SD interrupt are **unproven** on the console | |
| Watchdog | WDT4 model | none armed, none proven | section 3 |
| Thermal and fan | none | TMP451 one-shot **measured** (T2); fan and thermal trip not built | section 4 |
| Bluetooth, GPU | off (policy, `switch-no-gpu`) | off (no WIRELESS, no GPU feature) | the same on both |
| Input | OLED touch model only; the Erista guest has no TOUCH feature | Erista touch driver **unknown** | lock screen needs none, unlock does |

## 2. What the lock screen strictly needs on the device

Derived from the emulator run (SpringBoard shows the lock screen with GPU, Bluetooth and touch off) and the feature list. Not yet confirmed on any device.

| Need | Why | State |
| --- | --- | --- |
| Boot chain to XNU, VM up, the root volume from SD | launchd and SpringBoard run from it | loader and sector read **measured**; XNU's SD driver on the device **unproven** |
| A display that shows pixels | the lock screen is the only output | **read**: the kernel uses hekate's scanout; survival through XNU's early init **unknown** |
| A timebase and timers | scheduling | XNU's timer on real hardware **unproven** |
| Power and heat that survive a long boot | the emulator needed about 490 guest seconds | no thermal control, no hang recovery |
| Not needed: touch, GPU, Bluetooth, audio, wireless, charger | the emulator lock screen appeared without them | the battery indicator on the emulator comes from somewhere that was not traced; **unknown** whether it needs CHARGER |

The minimal feature set is therefore the empty one plus a working display and SD. Display, read from the tree (not run): `NativeGOPPresenter.cpp` copies pixels to the scanout that firmware already set up, so the kernel does not program the Erista's panel; hekate's display init does, before the handoff. The only panel code, `TegraPanel.cpp` in `SwitchBrightness`, is the OLED's Samsung AMS699VC01 DCS commands. So a lock screen on the Erista would rest on hekate's scanout staying alive, with no brightness control (the backlight on the Erista LCD is a different part). Whether the scanout survives XNU's early clock and reset handling is **unknown**. `ls drivers` also lists no thermal, fan or PWM driver, and only `NativeSwitchWatchdog` for watchdogs.

## 3. Hang recovery and the watchdog

What `ERISTA_T4A_RESET_PATH.md` settles: PSCI `SYSTEM_RESET` returns to hekate (**measured**, seven runs). A WDT0 expiry does not go through BL31, prepares no reboot to hekate, and where the console lands is **unknown**: it may cold boot, enter RCM, stay dark or loop. POWER hold recovery is cited from Nintendo and was never tried. T4-R read the TKE block (all zero) and returned.

Open items, in the order they block:

1. Which timer resets the system from an A57 and what `PMC2CAR` resets (TRM, not in the repository).
2. Whether the TKE configuration survives its own reset and where the console lands. Only an armed run answers it, and that is forbidden now.
3. Whether the MAX77620 watchdog (I2C5, 0x3C) is a usable alternative. No PMIC register has been read on the console.
4. The kernel side: a disarm before `SYSTEM_RESET` and before any panic with a reboot delay, because the panic path's `disarm_watchdog` writes the same registers.

Concrete design, nothing built:

- Keep the existing stop path (the person at the console with POWER, plus the timed `SYSTEM_RESET` after VM done) as the only protection until an expiry has been observed to land in a known place.
- Step A (read only, host-testable): a loader step that prints the TKE watchdog state of WDT0 and WDT4 with the repository's idle, dormant and busy classification (`kernel/switch/diag/heartbeat.h`). It writes nothing. It is an MMIO read and needs the owner's approval and an allowlist entry, so it is not built here.
- Step B (the first write, owner gate): arm WDT0 on timer 5 with a short period in a loader that never starts XNU, then observe where the console lands. This is the "armed watchdog" run that T4-A2 describes. It changes what hardware does, so it waits for the owner.
- Step C: only after B, arm it in the XNU run, with the disarm path tested on the emulator's WDT4 model first (the model exists; the host harness is `tools/emu/wdtmodel`).

## 4. Temperature, fan and overheat protection

Facts, from `ERISTA_THERMAL.md` and `ERISTA_THERMAL_DESIGN.md`: hekate protects the console only with its Nyx loop (read the TMP451, set the fan from a table) and never arms a hardware thermal reset. Nyx stops the fan and the 5 V rail before it hands over, so XNU starts with the fan off. The TMP451 answered at I2C1 0x4C with ID 0x55 (T1 v3) and one-shot conversions changed both temperatures (T2). One run showed 29 to 35 C before and after short diagnostics; nothing was measured during a long XNU run.

What a first run needs, smallest first:

| Item | Kind | State |
| --- | --- | --- |
| External temperature check by the owner (a thermometer on the case, Nyx before and after) | procedure | usable now, no code |
| A read-only TMP451 poll during the run, shown on screen | loader or kernel code, I2C1 reads | the T2 sequence exists; a poll during XNU does not. The kernel's I2C controller use is not proven on the device |
| Fan on at a fixed low duty | T3: pinmux, GPIO A5 and CC4, PWM_CSR_1; the 5 V rail is shared with USB | design, never run; a wrong write acts on a shared rail |
| SOC_THERM thermtrip | needs sensor clocks, fuse calibration and a PMC command that the packaged DTB does not give | not minimal; a trip cannot be tested by heating the console |
| `SWITCH_FEATURE_THERMAL` (fan, CPU operating point) | kernel feature | stays off; a feature bit is not forced |

Honest reading: without T3, a long boot has no fan and no automatic protection. The emulator needed about 490 guest seconds to reach Boot Complete. How many real seconds that is on the device is unknown, so the heat is unknown too.

## 5. Safe order and pass conditions

Each step has its own pass condition and its own owner approval. Steps 1 to 3 run on the Mac and the emulator only.

| # | Step | Pass condition | Gate |
| --- | --- | --- | --- |
| 1 | Pin the Erista run without `switch-no-bt` (screen seen by the owner 2026-12-04) | `pin_run` on that run, then `verify_run` against it | emulator |
| 2 | Fan and heat policy as host code (section 8) | `bazel test //kits/SwitchFan/test:all` | host |
| 3 | Display path survey (done in section 2 as a first reading): confirm on the emulator that the Erista run draws only through the firmware scanout | the GOP presenter counters in the run's log, no panel code in the path | emulator |
| 4 | Read-only TKE state step (Step A above) | the printed idle state, return to hekate | owner approval, device run |
| 5 | Read-only TMP451 poll over a long dwell, no XNU | temperatures logged for the full dwell with an external reading | owner approval, device run |
| 6 | T3 fan step | fan edges counted, off sequence returns to the hekate state | owner approval, device run |
| 7 | Step B, the armed watchdog in a loader | the landing place observed and written down | owner approval, device run |
| 8 | The first XNU run on features 0, `boot` 0 on a card the owner prepares, person at the console with POWER | VM done, stop, return to hekate | owner: run condition |
| 9 | Boot to the lock screen with a short time limit and the temperature watched | lock screen seen, case temperature under the owner's limit, clean stop | owner |

Steps 4 to 9 stay frozen until the owner opens them. Nothing in this table is a waiver of T3 or T4.

## 6. OLED

Out of scope. No regression pair is run.

## 7. Conditions for a safe device boot test

Nothing here opens a step. It lists what must be true before the owner opens step 8 (the first XNU run), and which of those the repository can already show. The owner decides each line.

| Condition | Why | State |
| --- | --- | --- |
| Kernel built at a commit whose emulator run is pinned and verified with `verify_run` | the device run must be the configuration that passed | emulator pin and the policy-change run exist; the device kernel file's own hash is recorded before use (the pinned run's external kernel is unconfirmed) |
| `boot` 0 and features 0 in the package, checked from the built files, not from memory | the Erista row boots nothing and enables nothing | existing package tests; the owner's check of the card contents |
| A card prepared by the owner, never one holding data the owner needs | the loader reads it; nothing here writes a card | owner |
| The person at the console, a hand on POWER, a thermometer on the case, a stated time limit | no fan, no hang recovery, no thermal trip exist | procedure, no code |
| The recovery path tried in advance without XNU: RCM with the jig and hekate injection from the Mac, and the POWER hold | the T4-A landing place is unknown, so the way back must be known to work first | owner; POWER hold was never tried |
| One run, no retry, record the result before another | a surprise ends the work | procedure |
| The stop path in the run: timed `SYSTEM_RESET` after VM done, returning to hekate | the only software stop proven from the loader | built offline, never run after XNU owns the core |
| The T3 and T4 hold either stays or the owner writes the waiver | `ERISTA_FIRST_XNU_BLOCKERS.md` row 7 | owner |

Pass for that run: VM done reached, the console returns to hekate by the timed reset, case temperature under the owner's limit. Fail or surprise: stop, record, no second run. A lock screen on the device is step 9, with its own approval.

Host work that stays open and safe (the first item is now done, section 8): the display survival question can be narrowed on the emulator by counting presenter transfers; the WDT disarm test on the existing model; a host parser for the TKE state step's output once that step exists.

## 8. Host code written for the device work, and what it does not do

`kits/SwitchFan/SwitchFan.h` (pure functions, no register access, 9 host tests, 9 mutants killed by hand with the shim):

- `switch_fan_pwm_word`: hekate's inverted `PWM_CSR_1` word. Duty 51 gives `0x80B90000` as `ERISTA_T3_FAN_DESIGN.md` W2 says, duty 0 hekate's off word `0x81000000`, duty over 236 is capped.
- `switch_fan_curve`: Nyx's table (52, 47, 42 and 39 C) with its hold at 40 and 41 C. A held duty that is not a step of the table falls to off.
- `switch_fan_rpm`: hekate's tachometer figure over a window; a floor, because a polled count loses edges.
- `switch_tmp451_decode`: the 12 bit value in 62.5 mC steps. No reading while a conversion is in flight, when the remote diode is open, or in the extended range.
- `switch_fan_decide`: a missing or stale reading never lowers the fan (answer: top step), a reading at the owner's limit asks for the stop path, and the limit is a parameter with no default.

Not done: no driver or loader step uses it yet, and no register is touched. Using it needs a T3 step (new allowlist entries, the 5 V rail), which is a device operation and waits for the owner. The limit values are the owner's to set. `drivers/SwitchPower/SwitchThermalLimits.h` has L4T's OLED figures (92.5 C shutdown, 96 C thermtrip); they are not copied into the Erista path.

## 9. Approvals to ask for, in order

Nothing below is requested as done. Each is a written yes from the owner, one at a time, and a no or a surprise stops the list. Common to all: Erista HAC-001, hekate 6.5.5 started from Nyx "More configs", Auto Boot off, one run and no retry, the person at the console, `boot` 0, features 0, a card prepared by the owner (an added `switchroot/<name>/` folder and one `.ini`, nothing existing overwritten).

| # | Operation | Writes | Risk | Recovery | Pass |
| --- | --- | --- | --- | --- | --- |
| A | **T4-A1** (`diag_t4a1`, built, audited, never run): arm timer 5 and WDT0 with no expiry action bit, read the status count across 0.5 s, stop it | six register writes in the TKE block (listed in `t4a1_regs.c`), no PMIC, no PMC | a hung read leaves the timer armed with no stop; an armed WDT0 may reset the SoC even without the action bits (not known) | POWER hold at least 12 s, then RCM with the jig and a hekate injection from the Mac; the hold was never rehearsed with an armed timer | status count falls by the expected ticks, timer stopped and read idle, return to hekate by itself, no manual hold |
| B | T3 fan step (needs code first: allowlist entries, a loader using `SwitchFan.h`) | PWM, pinmux, GPIO A5 and CC4 (the 5 V rail shared with USB) | wrong write acts on the USB VBUS rail; fan stays on after a stop | the off sequence runs in the image; POWER hold; Nyx sets the fan itself | edges counted at duty 51, off sequence leaves hekate's own off word |
| C | WDT0 expiry observation (needs T4-A1 passed, then a loader that arms it with the reset action and waits) | the same block, with bit 15 | the console may land outside hekate, dark or in a loop | the same, plus RCM from the off state | the landing place observed and written down, whichever it is |
| D | First XNU run to VM done and the timed `SYSTEM_RESET` (section 7) | the kernel's own, with `boot` 1 for the Erista row only if the owner sets it | no fan, no hang recovery until B and C are done | the person's POWER hold; the stop path | returns to hekate by the timed reset, case temperature under the owner's limit |
| E | Lock screen on the device | none beyond D | heat over a long boot | as D | the lock screen drawn |

A is the next one; its preparation is `ERISTA_T4A1_PREP.md` (owner approved the preparation 2026-12-04 11:04 JST, not the run). Whether `diag_t4a1` is the right first step, or a shorter armed time first, is the owner's call; its limits are from the T4-A1-R measurements (read latency about 3 us, clock deviation under 1 permille).
