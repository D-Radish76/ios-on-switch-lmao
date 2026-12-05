# Erista: iOS 17 direct boot

Goal: SpringBoard on the Erista with no VM-done stop. Nothing here has run on a device.

## Target

`//boot:erista_ios17_boot` boots the Erista row with the first XNU package's conditions except the stop: trace kernel, one core, features 0, debug profile. It has its own flag, `--//boot:erista_ios17_boot_run` (default off), so the first XNU flag cannot build it. Without the flag the board table keeps the Erista at boot 0.

`board_header.py derive` takes `--full-run` or `--stop-after-vm`, never both and never neither. Only targets in `_FULL_RUN_TARGETS` may be full runs.

Not approved: building with the flag on, writing a card, running.

## Card

`card_xnu.sh` takes `EXTRA_FILES="path ..."` for files that must be new on the card, such as `bootloader/payloads/install-ios.bin`. They are never stashed or overwritten and restore removes them only while they still match the record.

## Findings that need an owner decision

- `SwitchThermal.cpp` is OLED only (TMP451 offset, DFLL, CPU rail). With features 0 nothing manages the fan or temperature on an Erista boot. An Erista fan and temperature service would be new kernel code with hardware writes.
- A hang lands dark and needs POWER for about 5 s, then RCM. The kernel's own heartbeat uses WDT4 and is debug only; whether to arm a watchdog in a long boot is open.
- The SD driver writes MAX77620 LDO2 for SDR104 and panics if that fails. `switch-no-sd-uhs` in `switchroot/ios/bootargs.txt` skips it.
- After VM done, unread: macro-generated STARTUP entries and `ml_init_timebase` without `pe_arm_init_timer` (see `ERISTA_XNU_EARLY_INIT.md`).
