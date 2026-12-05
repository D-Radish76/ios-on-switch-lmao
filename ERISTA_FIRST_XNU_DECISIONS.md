# First XNU run: the four decisions, as proposals

2026-12-05. Every row is a proposal for the owner to accept, change or refuse in writing. Nothing here approves a run, opens the boot gate or sets `boot`.

| # | Decision | Proposal | Evidence it rests on | What stays open |
| --- | --- | --- | --- | --- |
| 1 | Stop path | A person at the console with POWER the whole run, plus the timed `SYSTEM_RESET` 15 s after the VM text. The stop rules of `ERISTA_FIRST_XNU_RUN.md` stay as they are. No timer is carried into this loader | the timed reset returned to hekate in seven runs from the loader at EL1. C2 (2026-12-05): a console that went dark after a WDT0 timeout stayed dark, and POWER about 5 s, then RCM and the hekate payload, recovered it once | the reset after XNU owns the core is untried. A hang before the VM text has no autonomous stop, the fan is off and nothing reads a temperature. Marks that keep arriving are bounded only by the person (up to about 10.5 minutes by the rules) |
| 2 | Seed | Owner's policy (2026-12-05): the pinned seed, for this first VM-done run only; package `//boot:erista_first_xnu`. The stack guard and slide are the same on every console, which a trace boot that stops after VM does not need to hide. The per-install seed (`erista_first_xnu_seeded`) is for any later run | `ERISTA_RANDOM_SEED.md` | the seeded build has not run on the Mac and is not needed now |
| 3 | `boot` 1 | `--//boot:erista_boot_run=true` for the one build that goes on the card (`erista_first_xnu` or the seeded one), with the trace kernel, one core, features 0, stop after VM. The flag is not set anywhere else and `SwitchBoard.h` keeps the Erista row at boot 0 | the gate and its must-fail builds passed on the Mac (16 of 16; release and no-trace builds refused; flag off gives no BoardHeader action) | the flagged package is a bootable Erista package: the card is labelled, holds only that entry's files, and the run stays attended |
| 4 | Run condition and run | One run, no retry, no retry after an abnormal end. Start only after: the Mac's `xnu_mac_all.sh` and `mac_all.sh` passed on one commit (done at `e645db95a` except the loader margin, see below); off at least 5 minutes first, Nyx 35 C or less (owner, 2026-12-05); battery charged; table; Joy-Con off; video from the first U-Boot line. Stop on the rules of the run sheet and on a total cap, proposed at 60 s from mark 1 to `XNU VM INITIALIZED` (no stage time is measured; the figure is the owner's to set, and a person holding POWER enforces it, nothing in the package does) | `ERISTA_FIRST_XNU_RUN.md` | what the screen shows is first measured by this run; the time from selection to hekate is unmeasured |

T3 and T4: T4-A1, C1, C2 are done. T3-W is built and unrun. Either accept the written waiver of T3 (the run needs nothing more from it) or run T3-W first; the VM-done run does not depend on T3-W's result.

## Written wording, if accepted

"I approve one attended run of the Erista first XNU package built with `--//boot:erista_boot_run=true` from commit <hash>, seed <per-install | pinned>, stop path as in `ERISTA_FIRST_XNU_RUN.md`, one attempt, T3 waived (or T3-W passed). Operation: the card holds only that entry; hekate starts it; the loader runs XNU on one core until `arm_vm_init` returns; a timed PSCI reset follows. Risk: a hang before the VM text with the fan off and no temperature read; the reset after XNU is untried. Recovery: hold POWER about 5 s, then RCM and the hekate payload. Pass: marks 1 to 21, `XNU VM INITIALIZED`, `ARM_VM_INIT RETURNED AFTER STAGE 21`, and hekate back by itself after the timed reset."

## The card

`tools/package/card_xnu.sh` (host tested on a scratch card, not run on a real one). The package overwrites an iOS entry, so the old `ios*.ini`, icon and `switchroot/ios` are moved into `_first_xnu_stash` and put back, hash-checked against the listing taken before. Only five files go on the card; `overlay/`, `bootstrap/` and `installer-bundle.json` stay off because the run stops after `arm_vm_init` and has no root.

```
tools/package/card_xnu.sh record  PKG                  # once, from the built package; report the five hashes first
tools/package/card_xnu.sh check   PKG CARD             # reads only
tools/package/card_xnu.sh apply   PKG CARD --approved ios-first-xnu     # after the written approval
tools/package/card_xnu.sh verify  CARD                 # after eject and re-insert
tools/package/card_xnu.sh restore CARD --approved ios-first-xnu         # after the run
```

The record is taken from the package that was built, so it checks the copy, not the build: the build's hashes are the ones the Mac reports before the card is touched.

## The flagged build, after the owner approves it

The flagged loader and script differ from the boot 0 package measured so far, so the margin and slot checks are run again on it, with the commands of `ERISTA_FIRST_XNU_MAC.md` section 5 plus `--//boot:erista_boot_run=true` in `flags`. No card is written by them.

## Mac, one batch

```
tools/package/xnu_mac_all.sh                       # now finds the loader by output group and checks the package's loader slot
python3 tools/package/erista_seeded_build.py build # only if the seeded package is chosen
```
