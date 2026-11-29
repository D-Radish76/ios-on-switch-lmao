# T4-A1 detailed design

The counter only variant is implemented as an offline image (`ERISTA_T4A1_RUN.md`). It is not approved to be copied or run. The host model in `tools/t4a0` is the reference for every step, and its results are model results, not evidence about the console. The reset enabled variant (A2) is not implemented.

Mac record of `030ada8c2` (owner, 2026-11-29 15:20 JST): Bazel 2 of 2 PASS, base C test 139807 and extension C test 52705 checks with 0 failures, `diag_images` exit 0, twelve hashes unchanged, diff exit 0.

Mac record of `aa240813c` (owner, 2026-11-29): Bazel regression 2 of 2 PASS, C tests 0 failures (counts not reported), `diag_images` exit 0, the twelve diagnostic hashes unchanged, diff exit 0.

## Split

| Image | Config word | What it shows |
| --- | --- | --- |
| T4-A1 (first candidate) | counter only: `id \| T << 4`, bits 12 to 15 clear | Whether the block counts and STS moves as modelled. |
| T4-A2 | reset enabled: bit 15 set | Whether an expiry resets the console and where it lands. |

A2 is not designed here beyond what the host model already checks. Only the reset enabled params are refused by default in the model (`allow_reset_output` is off).

## What bit 15 is, and why there is no guarantee

| Source | What it says |
| --- | --- |
| hekate `bdk/soc/timer.h` | CFG bit 12 `IRQENABL_EN`, 13 `FIQENABL_EN`, 14 `SYSRESET_EN`, 15 `PMCRESET_EN`, id in 3:0, period in 11:4. WDT4 CONFIG is `0x100 + 0x80`, so the WDT stride is 0x20. TMR8 and TMR9 PTV are `0x78` and `0x80`. |
| hekate `bdk/soc/timer.c` | `watchdog_start` writes UNLOCK, TMR9 PTV, WDT4 CFG with `TIMER_SRC(9) \| TIMER_PER(1) \| mode`, then START; `mode` comes from the caller. `watchdog_end` clears PTV, unlocks, writes START ("re-arm to clear any interrupts"), then DISABLE. |
| Linux mainline `tegra_wdt.c` | Defines only `INT_EN` (bit 12) and `PMC2CAR_RST_EN` (bit 15). Start writes PTV 250000, then CFG with the timer id, the timeout shifted by 4 and bit 15, then START. Stop: UNLOCK, DISABLE, PTV 0. Timer 5 (PTV offset 0x60). |
| Android Tegra kernel `tegra_wdt.c` (older SoCs) | Defines `INT_EN` 12, `SYS_RST_EN` 14, `PMC2CAR_RST_EN` 15; the enable path sets bit 15, plus bit 12 when it uses the IRQ. |
| NVIDIA t21x driver (Switchroot kernel) | Sets bit 15, period field 1, timer from the DT (7 on this console). |
| NVIDIA L4T 28.2 guide | "the WDT0 hardware sends a reset signal to the CPU". Bit meanings are left to the TRM. |
| NVIDIA forum thread (TX1, 2018) | Quotes the TRM (8.6, p. 217) as four expiry stages: IRQ, FIQ, CPU or COP reset, system reset. A user who set only `SystemResetEnable` got no working reboot; the answers do not settle whether the system reset happened and failed to boot, or never fired. |

What follows from this:

- Bit 15 is named as the PMC to CAR reset enable. Bit 14 is a separate system reset enable. Both exist on the T210 block per hekate.
- No source says that clearing bits 12 to 15 prevents every reset. The third stage is a CPU or COP reset in the TRM description, and no source says it needs one of those bits. The TRM was not reachable here.
- So the counter only image is lower risk, not a guarantee. If an expiry happened with a reset path enabled by something unknown, the console could reset. The model's "no reset without bits 14 and 15" is the model's rule, not a measured one.
- Other reset paths not excluded: stage 3 as above; the PMIC watchdog (never armed by this project, and not touched here); the owner's Linux `dmesg` line about a PMIC watchdog stays a hint only.

Counting with the expiry actions disabled is not described by any source. The model assumes the counter keeps running and the expiry field saturates at 3. STS behaviour in that state is unmeasured.

## Choices

| Choice | Value | Why |
| --- | --- | --- |
| Profile | mainline: PTV 250000 us, period field T | A tick is 0.25 s, so a count decrease shows within a second. The NVIDIA profile (period 1) cannot show one before its first expiry. |
| Timer | TMR5, PTV `0x60005060`, CFG id 5 | Mainline's choice (timer 5 at offset 0x60). T4-R read the PTV as 0. The Switchroot DT and the NVIDIA driver pick timer 7; that stays a read only conflict check. |
| T | 120 s | Provisional. In counter only mode the fourth expiry (after 120 s) is not meant to reset anything; the run ends within 3 s whatever happens. |
| RCM request | out of scope | PMC_SCRATCH0 is not touched. |

TMR5 and the conflict check: hekate's spacing (TMR8 at 0x78, TMR9 at 0x80) supports 8 bytes per timer, so 5 at 0x60 and 7 at 0x70 are consistent. Both candidates must read PTV 0 before anything is written. hekate itself uses WDT4 with TMR9 and ends it afterwards; neither is in the A1 allowlist.

## Sequence

All accesses are 32 bit and pass one allowlist. Anything else stops the run before it reaches a device.

1. Params must rebuild exactly from profile, source and timeout, in counter only mode, with no expiry action bit. Reset enabled params are refused unless a separate switch (off) is set.
2. Read TMR7 PTV (`0x60005070`). Nonzero: refuse, nothing written.
3. Read TMR5 PTV, CFG (`0x60005100`), STS (`0x60005104`). Any nonzero: refuse, nothing written (this covers COUNTER_ACTIVE).
4. Write PTV `0xc0000000 \| 250000`, read back. Write CFG `5 \| (T << 4)`, read back. Mismatch at either: stop sequence.
5. Write CMD `1` (START). A faulted START still counts as the one arm.
6. Read PTV and CFG back. Mismatch: stop sequence.
7. Confirm, below.
8. Stop sequence: UNLOCK `0xc45a`, CMD `2` (DISABLE), PTV `0`. Then read PTV and STS; both must read idle, otherwise STOP_FAILED.

No park and no wait for a reset in A1.

## The wait, and a stopped TMRUS

Step 7 reads TMRUS (`0x60005010`) and STS, waits, then reads TMRUS and STS again. The wait reads TMRUS until the interval reaches two PTV ticks (0.5 s for the mainline profile). The device image does not use the model's 64 read cap. It measures TMRUS against CNTPCT for 10 ms before any write, refuses to continue if they disagree by more than 50 permille (at most 200,000 reads), and sizes the wait read cap as the reads that fit in 2 s. CNTPCT also holds a 2 s deadline, and a 5 s armed limit is checked after every drawn line. The model's 64 stays a model value.

- A frozen TMRUS ends at the CNTPCT deadline and the stop runs.
- A TMRUS that runs backwards ends the wait as a clock fault.
- A slow or fast TMRUS after START is a clock mismatch.
- A CNTPCT that never advances ends at the read cap.

0.6 s against 0.5 s: 0.6 s was a margin figure in the earlier text that the model never enforced. The rule is two ticks, 0.5 s.

A read that hangs is not helped by any cap or deadline, and cannot be recovered by software. The loop is a poll, a departure from the project's interrupt rule, and needs the same review as T3's tach window.

## Failure handling

| Event | End state | Writes after the failure |
| --- | --- | --- |
| Busy timer, nonzero STS, bad params, reset params without the switch | REFUSED | none |
| Read or write fault, read back mismatch, failed confirm, wait cap | STOPPED, or STOP_FAILED if a stop write or the idle read fails | the three stop writes |
| Stop write faulted | STOP_FAILED, step kept | no later stop write |
| Hang | HUNG | none, no further access |
| Second arm in one run | REFUSED | none |

STOP_FAILED and HUNG end the run with a red line and a halt. The loader must not reset from them. A STOP_FAILED counter only run leaves a counting timer; whether it can then reset the console is the open question above.

## Host model, what is checked

Reset profile and counter only profile are separate parameter sets (`reset_output`), rebuilt from the profile and timeout; every bit of the words, both addresses, the profile and the timeout was flipped for both profiles and refused. Counter only words equal the reset words with bits 12 to 15 cleared, for every timeout from 1 to 255 s, both profiles, both timers. A CFG write carrying any of bits 12 to 15 is refused by the gate and by the guard in counter only mode. Past four expiries the model resets with bit 14 or 15 set, and only counts without them; the counter still stops. Fault sweeps over the wait keep the invariants. The mutation test removes 32 refusals one at a time; two checks (the mode value above 1 and the guard's own bit mask) are defence only, since the exact word rebuild and the exact word match catch the same inputs first.

## Registers and what is not confirmed

| Item | Source | Status |
| --- | --- | --- |
| PTV EN bit 31, PERIODIC bit 30, count 29 bits | drivers, hekate | read from driver text |
| CFG id 3:0, period 11:4, bits 12 to 15 | hekate `timer.h`, Linux, Android kernel | read from source |
| STS COUNTER_ACTIVE bit 0, count 11:4, expiry 13:12 | Linux, NVIDIA t21x | read from source; behaviour on the console not measured |
| CMD START bit 0, DISABLE bit 1, UNLOCK `0xc45a` | drivers, hekate | read from source |
| WDT stride 0x20, timer stride 8 | hekate defines for WDT4, TMR8, TMR9 | supported by source, not by a TRM table |
| Timer 5 at `0x60005060`, timer 7 at `0x60005070` | drivers, `heartbeat.h` | source, not a TRM table |
| WDT0 at `0x60005100` bound to the id in CFG | drivers | assumption |
| That bits 12 to 15 clear means no reset | none | unknown, see above |
| Counter behaviour with expiry actions off | none | model assumption |
| STS count rule (one count per PTV tick) | model | not measured |
| That PTV 0 plus DISABLE stops everything, with no START first | Linux, hekate differs | not measured; hekate re-arms before disabling to clear interrupts, which matters only with IRQ or FIQ enabled |
| Timer 5 free of other firmware | T4-R read PTV 0 once; T4-A1-R read TMR5, TMR7, CONFIG and STATUS as 0 in 8 rounds | two boots, read only |
| TMRUS runs at 1 MHz at this point of boot | T4-A1-R: deviation under 1 permille against CNTPCT over 10, 50 and 200 ms | measured once, same clock source |
| Read latency for the wait cap | T4-A1-R: 2.6 to 3.5 us per timed read, about 7 us per loop pass | measured once, reads only |

## For the owner

- If A1 is ever approved it needs its own image, allowlist, audit and run sheet, each reviewed before any card copy. T3's HOLD does not change.
- Decide whether a counter only run, with no guarantee against a reset, is acceptable for a first watchdog access, or whether the TRM must be found first.
