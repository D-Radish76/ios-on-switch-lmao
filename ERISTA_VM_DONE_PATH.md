# Erista: the path to the first VM done

Written 2026-12-04. Nothing here approves a run: `boot` stays 0, the feature mask 0, every device operation needs its own written approval. It lists what stands between the repository and one attended XNU run that stops after `arm_vm_init`, and what can move before the owner decides.

## Blockers, in the order they clear

| # | Blocker | Who | State |
| --- | --- | --- | --- |
| 1 | One commit verified on the Mac (tests, builds, audits, hashes) | owner runs `tools/package/mac_all.sh` and `tools/package/xnu_mac_all.sh` | the diagnostic half passed at `065a9c47f`; the XNU half has not been run |
| 2 | Stop path accepted in writing: a person at the console and the timed `SYSTEM_RESET` after the VM text | owner | open |
| 3 | T3 and T4 built, or waived in writing | owner | T4-A1, C1 and T2-L passed; C2 ran once (dark at about 40 s, no return, recovered by hand; consistent with a WDT0 reset, not proven); T3 is held and T3-W (T3 with the timer, `reset_seen` 0) is built and unrun. A waiver removes both |
| 4 | Seed decision | owner | open (`ERISTA_RANDOM_SEED.md`) |
| 5 | `boot` 1 for the test build only (`--//boot:erista_boot_run`, off by default) | owner | the gate exists, the flag is not approved |
| 6 | Run condition and the run itself | owner | held, not approved |

Blockers 2 to 6 are decisions, not work. The fastest route is the written waiver of T3 and T4 (option C of `ERISTA_FIRST_XNU_REMAINING.md`): it needs blocker 1 and the decisions, and no further diagnostic. C2 is only useful if the owner wants an autonomous stop for a hang before the VM text, and it is read as a measurement of the reset, not as a stop that replaces the person.

## Kernel side, no device needed

- Apple only system registers and the Apple architecture macros in `kernel/xnu-10063.141.1/osfmk/arm64` outside `start.s` (`machine_routines_asm.s`, `caches_asm.s`, `locore.s`, `cswitch.s`, `sleh.c`, `cpu.c`, `machine_routines.c`, `pcb.c`, `status.c`) were scanned for `S3_*_c11/c15` encodings, `ARM64_REG_*HID/LSU/CYC/ACC/APCTL/KERNKEY/IPI/VMSA` and `APPLE_ARM64_ARCH_FAMILY`/`HAS_APPLE*`. Every use is under a preprocessor guard except two feature flag definitions in `cswitch.s` (`CSWITCH_ROP_KEYS`, `CSWITCH_JOP_KEYS`), which are macros, not instructions. That closes the first half of item A7 of `ERISTA_FIRST_XNU_REMAINING.md` for the 10063 tree. The scan is a text scan with a simple guard tracker, so a use hidden behind a macro is not covered.
- The other two A7 items, macro generated STARTUP entries and `ml_init_timebase` without `pe_arm_init_timer`, do not lie on the path to VM done: in `arm_init.c` the stop follows `arm_vm_init` and precedes `serial_init`, `kernel_startup_initialize_upto`, `PE_init_platform(TRUE)` and `machine_startup`. `vm_done_order_test` keeps that order. They matter for the run after VM done, not for this one. iOS 27's tree has no stop and is not changed.

## What only the device can answer

`MPIDR_EL1`, `ID_AA64MMFR0_EL1.PARange` and `CPUECTLR_EL1` as XNU sees them; the A57 clock and voltage at the handoff; whether `wfe` wakes under XNU's own `CNTKCTL_EL1`; whether `SYSTEM_RESET` works once XNU owns the core; the time from reset back to hekate. The first run is what answers them.

## The Mac batch for the XNU package

`tools/package/xnu_mac_all.sh` builds the trace kernel and the unseeded first XNU package, runs `first_xnu_check.py` (kernel and loader margin), confirms the two builds that must fail (no trace, release), checks that no board header action exists with the gate off, and runs the gate tests. It does not pass `--//boot:erista_boot_run=true` and does not build the seeded package.

## Remaining before the first VM done run (2026-12-05)

Work on the repository side: none known. The kernel side items above are closed or off the path, and the XNU package passed the Mac at `7dc1150ab`.

What is left is the owner's:

1. `mac_all.sh` and `xnu_mac_all.sh` once at the commit that will be run (blocker 1). T3-W's Mac hashes come out of the same `mac_all.sh` if T3-W is wanted.
2. Blocker 3 is now a choice between a written waiver of T3 and T4 (the fastest, no more diagnostics) and one T3-W run. Either way T4 is done: C1 and C2 ran, and T3-W does not need more of C2.
3. Blocker 2 with one new fact: a WDT0 reset lands dark, not in hekate (C2). So the unattended-hang backstop is a person holding POWER, as before. The normal timed `SYSTEM_RESET` after the VM text is the stop path the other diagnostics already use, and hekate came back from it by itself every time.
4. Blockers 4 to 6: the seed decision, `boot` 1 for the test build, the run condition.

Still only the device answers: the register values, clock and voltage at the handoff, `wfe` under XNU's `CNTKCTL_EL1`, whether `SYSTEM_RESET` works once XNU owns the core, and what the reset cause register reads after a WDT reset (never read).
