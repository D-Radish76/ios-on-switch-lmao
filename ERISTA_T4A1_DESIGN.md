# T4-A1 detailed design (paper only)

Nothing here is implemented for a device. T4-A1 is the first image that would touch the watchdog block on the console. It is not approved to be written, built, copied or run. The host model in `tools/t4a0` is the reference for every step below, and its result is a model result, not evidence about the console.

## Choices

| Choice | Value | Why |
| --- | --- | --- |
| Profile | mainline: PTV 250000 us, period field T | One PTV tick is 0.25 s, so a count decrease shows within a second. The NVIDIA profile (period 1) cannot show one before its first expiry and needs a wait of up to T/4 s. |
| Timer | TMR5, PTV `0x60005060`, CFG id 5 | Mainline's choice. T4-R read this PTV as 0. |
| TMR7 | held | The Switchroot DT and the t21x driver pick it, but nothing was read from it on this console. It stays a read only conflict check. |
| T | 120 s (first expiry after 30 s) | Longer than the whole A1 window by a wide margin. Provisional, not a safety figure. |
| RCM request | out of scope | PMC_SCRATCH0 is not touched in A1. The model keeps it, off by default. |

## Sequence

All accesses are 32 bit and pass one allowlist. Anything else stops the run before it reaches a device.

1. Read TMR7 PTV (`0x60005070`). Nonzero: refuse, nothing written.
2. Read TMR5 PTV, CFG (`0x60005100`), STS (`0x60005104`). Any nonzero: refuse, nothing written. This also covers COUNTER_ACTIVE.
3. Write PTV `0xc0000000 | 250000`, read it back. Mismatch: stop sequence.
4. Write CFG `5 | (T << 4) | 0x8000`, read back. Mismatch: stop sequence.
5. Write CMD `1` (START). This is the one arm write of the run; a faulted START still counts as the arm.
6. Read PTV and CFG back. Mismatch: stop sequence.
7. Confirm: read TMRUS (`0x60005010`) and STS, wait, read TMRUS and STS again.
   - Need COUNTER_ACTIVE set at both reads, expiry field 0 at both, count at most T.
   - Need `t1 - t0` greater than 0 and below 2^31 (32 bit wrap safe).
   - Need the count lower at the second read. The wait must be at least two PTV ticks, so 0.6 s. A shorter wait cannot show a decrease and counts as a failure, never as a pass.
8. Stop sequence: write UNLOCK `0xc45a`, CMD `2` (DISABLE), PTV `0`. Read PTV and STS. Both must read idle, otherwise the end state is STOP_FAILED.

There is no park and no wait for a reset in A1. The run ends at step 8 whatever happened.

## The wait

The model has no wait, so this part is not covered by the host tests beyond the interval rule. The wait is a bounded spin on TMRUS with a hard deadline of 2 s from START; it is a departure from the interrupt rule in `CLAUDE.md`, as T3's tach window is, and is listed for review. An interrupt based wait needs timer interrupt setup that no diagnostic image has. If the deadline passes without the second read, the run stops through step 8.

Total time from START to the end of step 8 is under 3 s by design, against 30 s to the first expiry. If a bus access hangs, no software limit applies; the watchdog would reach its fourth expiry after 120 s. What it does then is the open question of A2 and the recovery design.

## Failure handling

| Event | End state | Writes after the failure |
| --- | --- | --- |
| Busy timer or nonzero STS before arming | REFUSED | none |
| Read or write fault, read back mismatch, failed confirm before or after START | STOPPED, or STOP_FAILED if a stop write or the idle read fails | the three stop writes |
| Stop write faulted | STOP_FAILED, step kept | no later stop write |
| Hang | HUNG | none, no further access |
| Second arm in one run | REFUSED | none |

STOP_FAILED and HUNG end the run with a red line and a halt. The loader must not reset from them.

## Registers and what is not confirmed

| Item | Source | Status |
| --- | --- | --- |
| PTV EN bit 31, PERIODIC bit 30, count 29 bits | `tegra_wdt_t21x.c`, Linux `tegra_wdt.c` | read from driver text |
| CFG id bits 3:0, period bits 11:4, bit 15 | same | read from driver text; bit 15 is `PMC2CAR_RST_EN` by name only |
| STS COUNTER_ACTIVE bit 0, count bits 11:4, expiry bits 13:12 | `tegra_wdt_t21x.c` | from the NVIDIA driver; field meaning on the console not measured |
| CMD START bit 0, DISABLE bit 1, UNLOCK `0xc45a` | same | from driver text |
| Timer 5 at `0x60005060`, timer 7 at `0x60005070` | drivers and `heartbeat.h` | assumption until a TRM table |
| WDT0 block at `0x60005100` with id to timer binding | drivers | assumption; the id is trusted, not read from hardware |
| TMR6, TMR9, TMR10, WDT4 addresses used for refusals | usual 8 byte spacing, 0x20 WDT stride | assumption |
| STS count rule (one count per PTV tick, expiry on period end) | model only | not measured |
| That PTV 0 plus DISABLE stops everything | drivers | not measured |
| Timer 5 free of other firmware | T4-R read PTV 0 once | one sample |
| What bit 15 does to the SoC after an expiry | none | unknown |
| TMRUS runs at 1 MHz at this point of boot | hekate use | assumption |

## For the owner

- A1 as written arms a watchdog that is allowed to reset the console. A variant without bit 15 would count and report STS but would not reset on expiry, which removes the stop failure risk from a first run. Whether bit 15 is the only reset path is not known, so the variant is a proposal, not yet modelled.
- If A1 is ever approved, it needs its own image, allowlist, audit and run sheet, each reviewed before any card copy. T3's HOLD does not change.
