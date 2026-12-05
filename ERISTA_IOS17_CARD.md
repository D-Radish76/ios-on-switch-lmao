# Erista: card for the iOS 17 direct boot

Nothing here is approved to run. Each step that writes needs its own written word from the owner: `ios-ios17-build` (the boot=1 build), `ios-ios17-boot` (the card files). The container write needs a separate decision about which partition it takes.

## Layout

| Where | What | Written by |
| --- | --- | --- |
| iOS partition (the card's Linux, Android or iOS partition made in hekate) | the APFS container: root, Data with the overlay and bootstrap | `bazel run //:image_to_card -- diskN --direct --yes`, from the Mac |
| FAT, `switchroot/ios/` | `bl31.bin`, `bl33.bin`, `bootlogo.bmp` | `tools/package/card_ios17.sh apply` |
| FAT, `bootloader/ini/ios.ini`, `bootloader/res/icon_ios_hue.bmp` | the hekate entry and icon | the same |
| FAT, `switchroot/ios/bootargs.txt` | not needed: the boot-args are baked in, and the file's words can only turn things off | none |

`overlay/`, `bootstrap/` and `installer-bundle.json` in the package stay off the card; the container already holds them.

## Order

1. Make the build with the approved script: `tools/package/ios17_boot_build.sh --approved ios-ios17-build`. It checks the loader margin and slot, the derived board table and the boot-args words, prints the hashes and records them in `~/ios17-record.txt`. It writes no card.
2. Write the container with `--direct`. This replaces everything on the iOS partition, and it also writes the OLED boot files to `switchroot/ios/` and the OLED hekate entry. Step 3 replaces them.
3. `tools/package/card_ios17.sh check PKG CARD` (reads only), then `apply PKG CARD --approved ios-ios17-boot`. Apply moves every existing `bootloader/ini/ios*.ini`, the old icon and the old `switchroot/ios` into `_ios17_stash`, copies the five files, and refuses while a stash exists.
4. Eject, re-insert, `card_ios17.sh verify CARD`: the five files against the record.
5. `card_ios17.sh restore CARD --approved ios-ios17-boot` puts the stashed files back after removing the five new ones, each only if it still hashes as recorded. It does not restore the container.

## First run, as proposed

- Attended, one run, no retry. Nyx at 35 C or less. Console off for 5 minutes beforehand.
- The stage the trace has reached stays on the panel; photograph it. The loader's stop codes come before the kernel (rows 16 and 18 of `ERISTA_NATIVE_PORT_PLAN.md` are unmeasured on the Erista).
- The fan service logs each duty change with the SoC temperature in the debug kernel, and panics at the top step on a bad sensor or at 50 C, and panics if it has not started 30 s after root boot began. It is the only thermal protection: the first run has no CPU throttling.
- A hang that does not panic: hold POWER about 5 s, then RCM. Do not rely on a watchdog reset returning to hekate.
- Limit the first run to a time the owner sets. Nothing in the kernel ends it.
- The fan protection has two gaps by design: the span before `switch_root_boot_prepare` is unmonitored, and in a total kernel hang the start cap's thread call and the fan timer do not run (`ERISTA_IOS17_DIRECT_BOOT.md`).
