# Erista: the path to the first VM done

Written 2026-12-04. Nothing here approves a run: `boot` stays 0, the feature mask 0, every device operation needs its own written approval. It lists what stands between the repository and one attended XNU run that stops after `arm_vm_init`, and what can move before the owner decides.

## Blockers, in the order they clear

| # | Blocker | Who | State |
| --- | --- | --- | --- |
| 1 | One commit verified on the Mac (tests, builds, audits, hashes) | owner runs `tools/package/mac_all.sh` and `tools/package/xnu_mac_all.sh` | the diagnostic half passed at `065a9c47f`; the XNU half has not been run |
| 2 | Stop path accepted in writing: a person at the console and the timed `SYSTEM_RESET` after the VM text | owner | open |
| 3 | T3 and T4 built, or waived in writing | owner | T4-A1 passed; C2 (WDT reset) is built and unrun; T3 is held. A waiver removes both |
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
