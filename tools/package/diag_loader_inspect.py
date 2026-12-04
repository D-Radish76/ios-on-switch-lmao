#!/usr/bin/env python3
"""What the D0 loader's binary may contain, read from its link map and its disassembly.

    diag_loader_inspect.py --map MAP --disassembly DIS [--report OUT] [--sd | --t1 | --t1r | --t1v3 | --t1t | --t2 | --s2 | --t4r | --t3r | --t3 | --t4a1 | --t4a1r]

Exits nonzero, naming every violation, when the link pulled in the normal loader's kernel path, when code writes a CPU
system register that WRITES does not list, or when an instruction outside the reviewed set is present. WRITES is the
review's list: every change to CPU state the diagnostic makes, and why.
"""

import argparse
import re
import sys
from pathlib import Path

# llvm-objdump's spelling of each msr target, what the write is for and how often it appears. entry.S is the normal
# loader's EL2 -> EL1 sequence.
WRITES = {
    'DAIFSet': ('mask D, A, I and F before anything runs', 3),
    'SPSel': ('use SP_ELx, not SP_EL0, for the private stack', 2),
    'VBAR_EL2': ('exception vectors at EL2, so a fault is reported', 1),
    'CNTHCTL_EL2': ('EL1 may read the counter and timer (3)', 1),
    'CNTVOFF_EL2': ('virtual counter offset 0', 1),
    'VPIDR_EL2': ('EL1 reads the real MIDR', 1),
    'VMPIDR_EL2': ('EL1 reads the real MPIDR', 1),
    'CPTR_EL2': ('no EL2 trap of EL1 FP/SIMD or trace', 1),
    'HSTR_EL2': ('no trap of EL1 CP15 accesses', 1),
    'CPACR_EL1': ('0: FP/SIMD stays off, the code uses integer registers only', 1),
    'SCTLR_EL1': ('EL1 starts with MMU, caches and alignment checks off', 1),
    'TTBR0_EL1': ('0: no translation tables, MMU stays off', 1),
    'TTBR1_EL1': ('0: no translation tables, MMU stays off', 1),
    'TCR_EL1': ('0: reset value', 1),
    'MAIR_EL1': ('0: reset value', 1),
    'CONTEXTIDR_EL1': ('0: reset value', 1),
    'CNTKCTL_EL1': ('0 at EL1 entry; then the event stream (EVNTEN, EVNTI 15) so the 15 s wait sleeps in wfe', 2),
    'SP_EL1': ('the EL1 stack, the same private stack', 1),
    'VBAR_EL1': ('exception vectors at EL1', 1),
    'HCR_EL2': ('RW only (EL1 is AArch64): no stage 2, no traps, no interrupt routing', 1),
    'SPSR_EL2': ('0x3c5: EL1h with D, A, I and F masked, for the eret', 1),
    'ELR_EL2': ('where the eret lands: the EL1 half of the entry', 1),
}
# Instructions other than loads, stores, arithmetic and branches that may appear, with how many times.
SPECIAL = {'eret': 1, 'smc': 1, 'tlbi': 1, 'wfe': 2}
FORBIDDEN_MNEMONICS = {
    'hvc',
    'svc',
    'ic',
    'dc',
    'at',
    'sys',
    'sysl',
    'brk',
    'hlt',
    'dcps1',
    'dcps2',
    'dcps3',
    'wfi',
    'sev',
    'sevl',
}
FORBIDDEN_SYMBOLS = (
    'loader_enter_kernel',
    'loader_blocks',
    'loader_copy',
    'loader_emc',
    'loader_seed',
    'loader_boot_args',
    'switch_sd_',
    'lz4_block',
    'exporter',
    'copy_tables',
    'kernel_window',
)
REQUIRED_SYMBOLS = ('switch_diag_read32', 'switch_diag_exit', 'switch_diag_after_transition', 'probe_show_exception')
# D1 links the same-boot SD reference validator and its reporting; nothing else of the storage path.
SD_SYMBOLS = ('switch_sd_card_reference_validate', 'switch_diag_sd_evaluate')
# The validator compares the controller address 0x700b0000 with the record's field and never uses it as an address;
# these are the only functions that may hold it as an immediate, and only in comparisons.
SD_CONTROLLER_HOLDERS = ('validate_reference', 'switch_sd_card_reference_validate', 'switch_sd_reference_validate')
# Constants of the validator that look like device addresses to DEVICE_IMMEDIATE: 0x76dc4190, a word of the CRC32 loop,
# and 0x52445349, the reference page's magic.
SD_CONSTANTS = {0x76DC, 0x5244}
SD_FUNCTIONS = ('switch_sd_crc32', *SD_CONTROLLER_HOLDERS)
# T1 links the I2C1 check (boot/diag/loader/t1*.c). Its device accesses all run through switch_t1_access, whose
# allowlist (t1_regs.c) refuses any register or value T1 does not list; the raw read and write are the only code that
# uses an address.
T1_SYMBOLS = ('switch_t1_run', 'switch_t1_access', 'switch_t1_read32', 'switch_t1_write32', 'switch_t1_may_write')
T1_GATE = 'switch_t1_access'
T1_WRITE32_BODY = re.compile(r'\A(?:mov\s+w(\d+), w0\s*\nstr\s+w1, \[x\1\]|str\s+w1, \[x0\])\s*\nret\s*\Z')
T1_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <(switch_t1_read32|switch_t1_write32)>')
# T1 v3 (boot/diag/loader/t1v3*.c) has the same shape as T1 under its own names and links nothing of T1 or T1-R.
T1V3_SYMBOLS = (
    'switch_t1v3_run',
    'switch_t1v3_access',
    'switch_t1v3_read32',
    'switch_t1v3_write32',
    'switch_t1v3_may_write',
)
T1V3_GATE = 'switch_t1v3_access'
T1V3_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <(switch_t1v3_read32|switch_t1v3_write32)>')
# T2 (boot/diag/loader/t2*.c) is T1 v3's shape under its own names, with its own allowlist, and links nothing of T1, T1-R,
# T1 v3 or T1-T. Its raw accesses are called only by switch_t2_access.
T2_SYMBOLS = (
    'switch_t2_run_on_hardware',
    'switch_t2_prelude',
    'switch_t2_run',
    'switch_t2_access',
    'switch_t2_read32',
    'switch_t2_write32',
    'switch_t2_may_write',
)
T2_GATE = 'switch_t2_access'
T2_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <(switch_t2_read32|switch_t2_write32)>')
# T1-R (boot/diag/loader/t1r*.c) only reads. It links no write counterpart of the raw read, and the code that forms or
# passes a device address (the allowlist, the gate, the raw read) holds no store except the gate's own stack saves.
T1R_SYMBOLS = ('switch_t1r_run', 'switch_t1r_access', 'switch_t1r_read32', 'switch_t1r_may_read', 'switch_t1r_address')
T1R_GATE = 'switch_t1r_access'
T1R_RAW = 'switch_t1r_read32'
T1R_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <switch_t1r_read32>')
T1R_ADDRESS_HOLDERS = ('switch_t1r_address', 'switch_t1r_may_read', 'switch_t1r_hekate_source', 'switch_t1r_read32')
# T1-T (boot/diag/loader/t1t*.c) is T1-R's shape for two controllers: one load, one caller, no store on an address path.
T1T_SYMBOLS = ('switch_t1t_run', 'switch_t1t_access', 'switch_t1t_read32', 'switch_t1t_may_read', 'switch_t1t_address')
T1T_GATE = 'switch_t1t_access'
T1T_RAW = 'switch_t1t_read32'
T1T_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <switch_t1t_read32>')
T1T_ADDRESS_HOLDERS = ('switch_t1t_address', 'switch_t1t_may_read', 'switch_t1t_read32')
# D0-S v2 (boot/diag/loader/s2*.c) reads four registers, three as 32 bit words and SDMMC1 Clock Control as 16 bit, and has no
# store counterpart of either raw read. It links nothing of the other stages and none of their allowlists.
S2_SYMBOLS = (
    'switch_s2_run_on_hardware',
    'switch_s2_run',
    'switch_s2_access',
    'switch_s2_read32',
    'switch_s2_read16',
    'switch_s2_width',
    'switch_s2_may_read',
    'switch_s2_address',
    'switch_s2_settle',
)
S2_GATE = 'switch_s2_access'
S2_RAW = 'switch_s2_read32'
S2_RAW16 = 'switch_s2_read16'
S2_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <switch_s2_read32>')
S2_CALL16 = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <switch_s2_read16>')
S2_ADDRESS_HOLDERS = ('switch_s2_address', 'switch_s2_width', 'switch_s2_may_read', 'switch_s2_read32', 'switch_s2_read16')
# T4-R (boot/diag/loader/t4r*.c) reads four TKE registers as 32 bit words and has no store counterpart. It links nothing of the
# other stages and none of their allowlists.
T4R_SYMBOLS = (
    'switch_t4r_run_on_hardware',
    'switch_t4r_run',
    'switch_t4r_access',
    'switch_t4r_read32',
    'switch_t4r_may_read',
    'switch_t4r_address',
    'switch_t4r_classify',
    'switch_t4r_advanced',
    'switch_t4r_settle',
)
T4R_GATE = 'switch_t4r_access'
T4R_RAW = 'switch_t4r_read32'
T4R_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <switch_t4r_read32>')
T4R_ADDRESS_HOLDERS = ('switch_t4r_address', 'switch_t4r_may_read', 'switch_t4r_read32')
STORE = re.compile(r'^(?:str|stp|stur|stlr|stxr|stnp|st[1-4])[a-z]*\b')
STACK_STORE = re.compile(r'\[(?:sp|x29)\b')
COMPARISONS = ('cmp', 'ccmp', 'cmn', 'ccmn', 'subs')
# The one place a device register address is formed. It loads and returns.
READ32_BODY = re.compile(r'\A(?:mov\s+w\d+, w0\s*\n)?ldr\s+w0, \[x\d+\]\s*\nret\s*\Z')
# The 16 bit counterpart (D0-S v2's Clock Control): one halfword load, zero-extended into w0.
READ16_BODY = re.compile(r'\A(?:mov\s+w\d+, w0\s*\n)?ldrh\s+w0, \[x\d+\]\s*\nret\s*\Z')
# Device addresses built as an immediate in code: 0x5000xxxx to 0x7fffxxxx, except the identity registers (0x7000....).
DEVICE_IMMEDIATE = re.compile(r'\b(?:movk|movz|mov)\s+[wx]\d+, #0x([0-9a-f]{4}), lsl #16')
# The same, as one `mov` of a 32 bit value: 0x50000000 to 0x7fffffff. Only the D1 inspection looks for it.
WHOLE_IMMEDIATE = re.compile(r'\bmov\s+[wx]\d+, #0x([0-9a-f]{8})\b')


# Every 32 bit word of the T1 v3 image that lies in the CAR or I2C1 page is one of these, once. They are the allowlist's
# table (boot/diag/loader/t1v3_regs.c) as the linker laid it out, so an address added by any other file shows.
T1V3_PAGES = ((0x60006000, 0x60007000), (0x7000C000, 0x7000D000))
T1V3_ADDRESSES = frozenset(
    {
        0x60006004, 0x60006010, 0x60006124, 0x600060A0,
        0x7000C000, 0x7000C004, 0x7000C00C, 0x7000C01C, 0x7000C068, 0x7000C06C, 0x7000C08C, 0x7000C094, 0x7000C098,
    }
)  # fmt: skip


# T1-T's allowlist (boot/diag/loader/t1t_regs.c) as the linker laid it out: the CAR words, then I2C1 and I2C5 by offset.
T1T_PAGES = ((0x60006000, 0x60007000), (0x7000C000, 0x7000E000))
T1T_ADDRESSES = frozenset(
    {
        0x60006004, 0x60006008, 0x60006010, 0x60006014, 0x600060A0, 0x60006124, 0x60006128,
        0x60006198, 0x600061B8, 0x600063C4, 0x6000665C,
        *(base + offset for base in (0x7000C000, 0x7000D000) for offset in (0x00, 0x1C, 0x68, 0x6C, 0x8C, 0x94, 0x98)),
    }
)  # fmt: skip


# D0-S v2's allowlist (boot/diag/loader/s2_regs.c) as the linker laid it out: two CAR words and two SDMMC1 words.
S2_PAGES = ((0x60006000, 0x60007000), (0x700B0000, 0x700B1000))
# T3-R (boot/diag/loader/t3r*.c) reads 21 registers of the fan state as 32 bit words and has no store counterpart. It links
# nothing of the other stages and none of their allowlists.
T3R_SYMBOLS = (
    'switch_t3r_run_on_hardware',
    'switch_t3r_run',
    'switch_t3r_access',
    'switch_t3r_read32',
    'switch_t3r_may_read',
    'switch_t3r_address',
    'switch_t3r_sequence',
    'switch_t3r_pwm_gate',
    'switch_t3r_pwm_classify',
    'switch_t3r_expect',
    'switch_t3r_advanced',
    'switch_t3r_settle',
    'switch_t3r_budget_spent',
)
T3R_GATE = 'switch_t3r_access'
T3R_RAW = 'switch_t3r_read32'
T3R_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <switch_t3r_read32>')
T3R_ADDRESS_HOLDERS = ('switch_t3r_address', 'switch_t3r_may_read', 'switch_t3r_read32')
S2_ADDRESSES = frozenset({0x60006004, 0x60006010, 0x700B0024, 0x700B002C})

# T3 (boot/diag/loader/t3*.c) reads 20 registers and writes three of them, six reviewed words in all. It is T2's shape under
# its own names: every access runs through switch_t3_access, whose allowlist (t3_regs.c) refuses any register or value it does
# not list. It links nothing of the other stages, T3-R included.
T3_SYMBOLS = (
    'switch_t3_run_on_hardware',
    'switch_t3_run',
    'switch_t3_access',
    'switch_t3_read32',
    'switch_t3_write32',
    'switch_t3_may_read',
    'switch_t3_may_write',
    'switch_t3_address',
    'switch_t3_state_check',
    'switch_t3_count_window',
    'switch_t3_verdict',
    'switch_t3_spent',
)
# T3-W adds the reset timer behind T3's own gate: two sequences, and the six TKE words its allowlist lists (t3_regs.c).
T3W_SYMBOLS = ('switch_t3w_wdt_arm', 'switch_t3w_wdt_stop', 'switch_t3w_after_rail')
T3W_PAGE = (0x60005000, 0x60006000)
T3W_ADDRESSES = frozenset({0x60005060, 0x60005070, 0x60005100, 0x60005104, 0x60005108, 0x6000510C})
T3_GATE = 'switch_t3_access'
T3_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <(switch_t3_read32|switch_t3_write32)>')
# T3's allowlist as the linker laid it out: T3-R's read set without the TKE counter.
T3_PAGES = (
    (0x60006000, 0x60007000),
    (0x6000D000, 0x6000E000),
    (0x70003000, 0x70004000),
    (0x7000A000, 0x7000B000),
    (0x7000E400, 0x7000E800),
)
T3_ADDRESSES = frozenset(
    {
        0x60006004, 0x60006010, 0x7000A010, 0x7000320C, 0x700031EC, 0x7000304C, 0x700031A8,
        0x6000D000, 0x6000D010, 0x6000D020, 0x6000D700, 0x6000D710, 0x6000D720,
        0x6000D408, 0x6000D418, 0x6000D438, 0x6000D504, 0x6000D514, 0x7000E444, 0x7000E4E4,
    }
)  # fmt: skip

# T4-A1 (boot/diag/loader/t4a1*.c) reads five registers and writes two of them, six reviewed (register, value) pairs in all. It is
# T3's shape under its own names. Its writes never carry an expiry action bit: t4a1_regs.c holds the pairs and refuses any other.
T4A1_SYMBOLS = (
    'switch_t4a1_run_on_hardware',
    'switch_t4a1_run',
    'switch_t4a1_access',
    'switch_t4a1_read32',
    'switch_t4a1_write32',
    'switch_t4a1_may_read',
    'switch_t4a1_may_write',
    'switch_t4a1_address',
    'switch_t4a1_read_cap',
    'switch_t4a1_clocks_agree',
    'switch_t4a1_ticks_us',
    'switch_t4a1_ms_ticks',
    'switch_t4a1_counter',
    'switch_t4a1_settle',
)
T4A1_GATE = 'switch_t4a1_access'
T4A1_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <(switch_t4a1_read32|switch_t4a1_write32)>')
# T4-A1's allowlist as the linker laid it out: TMRUS, timer 5 and 7's PTV, WDT0's config, status, command and unlock.
T4A1_PAGES = ((0x60005000, 0x60006000),)
T4A1_ADDRESSES = frozenset({0x60005010, 0x60005060, 0x60005070, 0x60005100, 0x60005104, 0x60005108, 0x6000510C})

# T4-A1-R (boot/diag/loader/t4a1r*.c) reads the same five registers as T4-A1 and has no store counterpart, no write allowlist and no
# write gate. It links nothing of T4-A1: it must not be able to arm anything.
T4A1R_SYMBOLS = (
    'switch_t4a1r_run_on_hardware',
    'switch_t4a1r_run',
    'switch_t4a1r_access',
    'switch_t4a1r_read32',
    'switch_t4a1r_may_read',
    'switch_t4a1r_address',
    'switch_t4a1r_ticks_us',
    'switch_t4a1r_ticks_ns',
    'switch_t4a1r_ms_ticks',
    'switch_t4a1r_deviation_permille',
    'switch_t4a1r_not_ready',
    'switch_t4a1r_counter',
    'switch_t4a1r_settle',
)
T4A1R_GATE = 'switch_t4a1r_access'
T4A1R_RAW = 'switch_t4a1r_read32'
T4A1R_CALL = re.compile(r'\b(?:bl|b)\s+0x[0-9a-f]+ <switch_t4a1r_read32>')
T4A1R_ADDRESS_HOLDERS = ('switch_t4a1r_address', 'switch_t4a1r_may_read', 'switch_t4a1r_read32')
T4A1R_PAGES = ((0x60005000, 0x60006000),)
T4A1R_ADDRESSES = frozenset({0x60005010, 0x60005060, 0x60005070, 0x60005100, 0x60005104})

# T4-R's allowlist (boot/diag/loader/t4r_regs.c) as the linker laid it out: TMRUS, timer 5's PTV, WDT0's config and status.
T4R_PAGES = ((0x60005000, 0x60006000),)
T4R_ADDRESSES = frozenset({0x60005010, 0x60005060, 0x60005100, 0x60005104})

# T3-R's allowlist (boot/diag/loader/t3r_regs.c) as the linker laid it out, with the page of each block it reads: the TKE
# counter, CAR, the PWM controller, the pinmux pads, the GPIO controllers and the PMC.
T3R_PAGES = (
    (0x60005000, 0x60006000),
    (0x60006000, 0x60007000),
    (0x6000D000, 0x6000E000),
    (0x70003000, 0x70004000),
    (0x7000A000, 0x7000B000),
    (0x7000E400, 0x7000E800),
)
T3R_ADDRESSES = frozenset(
    {
        0x60005010,
        0x60006004,
        0x60006010,
        0x7000A010,
        0x7000320C,
        0x700031EC,
        0x7000304C,
        0x700031A8,
        0x6000D000,
        0x6000D010,
        0x6000D020,
        0x6000D700,
        0x6000D710,
        0x6000D720,
        0x6000D408,
        0x6000D418,
        0x6000D438,
        0x6000D504,
        0x6000D514,
        0x7000E444,
        0x7000E4E4,
    }
)


def inspect_map(  # noqa: PLR0913
    text: str,
    sd: bool = False,
    *,
    t1: bool = False,
    t1r: bool = False,
    t1v3: bool = False,
    t1t: bool = False,
    t2: bool = False,
    s2: bool = False,
    t4r: bool = False,
    t3r: bool = False,
    t3: bool = False,
    t4a1: bool = False,
    t4a1r: bool = False,
    t4a3: bool = False,  # C2 changes no linked symbol: the flag is accepted so one flag set serves the map and the disassembly
    t3w: bool = False,
) -> list[str]:
    forbidden = [name for name in FORBIDDEN_SYMBOLS if not (sd and name == 'switch_sd_')]
    problems = [f'the link has {name}' for name in forbidden if name in text]
    wanted = (
        *REQUIRED_SYMBOLS,
        *(SD_SYMBOLS if sd else ()),
        *(T1_SYMBOLS if t1 else ()),
        *(T1R_SYMBOLS if t1r else ()),
        *(T1V3_SYMBOLS if t1v3 else ()),
        *(T1T_SYMBOLS if t1t else ()),
        *(T2_SYMBOLS if t2 else ()),
        *(S2_SYMBOLS if s2 else ()),
        *(T4R_SYMBOLS if t4r else ()),
        *(T3R_SYMBOLS if t3r else ()),
        *(T3_SYMBOLS if t3 else ()),
        *(T3W_SYMBOLS if t3w else ()),
        *(T4A1_SYMBOLS if t4a1 else ()),
        *(T4A1R_SYMBOLS if t4a1r else ()),
    )
    problems += [f'the link lacks {name}' for name in wanted if name not in text]
    problems += [f'the link has {name} outside T1' for name in T1_SYMBOLS if not t1 and name in text]
    problems += [f'the link has {name} outside T1-R' for name in T1R_SYMBOLS if not t1r and name in text]
    problems += [f'the link has {name} outside T1 v3' for name in T1V3_SYMBOLS if not t1v3 and name in text]
    problems += [f'the link has {name} outside T1-T' for name in T1T_SYMBOLS if not t1t and name in text]
    problems += [f'the link has {name} outside T2' for name in T2_SYMBOLS if not t2 and name in text]
    problems += [f'the link has {name} outside D0-S v2' for name in S2_SYMBOLS if not s2 and name in text]
    problems += [f'the link has {name} outside T4-R' for name in T4R_SYMBOLS if not t4r and name in text]
    problems += [f'the link has {name} outside T3-R' for name in T3R_SYMBOLS if not t3r and name in text]
    problems += [f'the link has {name} outside T3' for name in T3_SYMBOLS if not t3 and name in text]
    problems += [f'the link has {name} outside T3-W' for name in T3W_SYMBOLS if not t3w and name in text]
    problems += [f'the link has {name} outside T4-A1' for name in T4A1_SYMBOLS if not t4a1 and name in text]
    problems += [f'the link has {name} outside T4-A1-R' for name in T4A1R_SYMBOLS if not t4a1r and name in text]
    if t4a1r:
        problems += [
            f'T4-A1-R links {name}'
            for name in (
                'switch_t1_', 'switch_t1r_', 'switch_t1v3_', 'switch_t1t_', 'switch_t2_', 'switch_s2_', 'switch_t4r_',
                'switch_t3r_', 'switch_t3_', 'switch_t4a1_', 'write32',
            )
            if name in text
        ]
    if t4a1:
        problems += [
            f'T4-A1 links {name}'
            for name in (
                'switch_t1_', 'switch_t1r_', 'switch_t1v3_', 'switch_t1t_', 'switch_t2_', 'switch_s2_', 'switch_t4r_',
                'switch_t3r_', 'switch_t3_', 'switch_t4a1r_',
            )
            if name in text
        ]
    if t3:
        problems += [
            f'T3 links {name}'
            for name in (
                'switch_t1_', 'switch_t1r_', 'switch_t1v3_', 'switch_t1t_', 'switch_t2_', 'switch_s2_', 'switch_t4r_',
                'switch_t3r_', 'switch_t4a1_', 'switch_t4a1r_',
            )
            if name in text
        ]
    if t3r:
        problems += [
            f'T3-R links {name}'
            for name in ('switch_t1_', 'switch_t1r_', 'switch_t1v3_', 'switch_t1t_', 'switch_t2_', 'switch_s2_', 'switch_t4r_', 'switch_t3r_write', 'switch_t3_', 'switch_t4a1_', 'switch_t4a1r_')
            if name in text
        ]
    if t4r:
        problems += [
            f'T4-R links {name}'
            for name in ('switch_t1_', 'switch_t1r_', 'switch_t1v3_', 'switch_t1t_', 'switch_t2_', 'switch_s2_', 'switch_t4r_write', 'switch_t3r_', 'switch_t4a1_', 'switch_t4a1r_')
            if name in text
        ]
    if s2:
        problems += [
            f'D0-S v2 links {name}'
            for name in ('switch_t1_', 'switch_t1r_', 'switch_t1v3_', 'switch_t1t_', 'switch_t2_', 'switch_s2_write')
            if name in text
        ]
    if t2:
        problems += [
            f'T2 links {name}'
            for name in ('switch_t1_', 'switch_t1r_', 'switch_t1v3_', 'switch_t1t_')
            if name in text
        ]
    if t1t:
        problems += [
            f'T1-T links {name}'
            for name in ('switch_t1t_write', 'switch_t1t_may_write', 'switch_t1_', 'switch_t1r_', 'switch_t1v3_')
            if name in text
        ]
    if t1r:
        problems += [f'T1-R links {name}' for name in ('switch_t1r_write', 'switch_t1_') if name in text]
    if t1v3:
        problems += [f'T1 v3 links {name}' for name in ('switch_t1_', 'switch_t1r_') if name in text]
    return problems


def functions(disassembly: str) -> dict[str, list[str]]:
    found: dict[str, list[str]] = {}
    current = None
    for line in disassembly.splitlines():
        header = re.match(r'^[0-9a-f]+ <([^>]+)>:', line)
        if header:
            current = found.setdefault(header.group(1), [])
        elif current is not None and re.match(r'^\s*[0-9a-f]+:', line):
            current.append(line.split(':', 1)[1].strip())
    return found


def controller_page_immediates(name: str, body: list[str]) -> list[str]:
    """Return the functions' `mov` of a value inside the SD controller's page; only the validator's compare may."""
    return [
        f'{name}: the SD controller address is formed in code: {instruction}'
        for instruction in body
        if (m := WHOLE_IMMEDIATE.search(instruction))
        and m.group(1).startswith('700b0')
        and not (name in SD_CONTROLLER_HOLDERS and m.group(1) == '700b0000')
    ]


def controller_uses(name: str, body: list[str]) -> list[str]:
    """Return what a function does with a register holding 0x700b0000 other than compare it.

    The immediate is built as `movz`/`movk ... #0x700b, lsl #16`; the register is tracked until it is written again.
    A load or store through it, or a copy of it, is a path to the SD controller by a formed address.
    """
    problems, held = [], None
    for instruction in body:
        mnemonic = instruction.split()[0] if instruction else ''
        built = re.match(
            r'(?:(?:movk|movz|mov)\s+([wx])(\d+), #0x700b, lsl #16|mov\s+([wx])(\d+), #0x700b0000\b)', instruction
        )
        if built:
            held = built.group(2) or built.group(4)
            continue
        if held is None or not re.search(rf'\b[wx]{held}\b', instruction):
            continue
        if re.match(rf'{mnemonic}\s+[wx]{held}\b', instruction) and mnemonic not in COMPARISONS:
            held = None
        elif mnemonic not in COMPARISONS:
            problems.append(f'{name}: the controller address is used other than in a comparison: {instruction}')
    return problems


def count_instructions(
    code: dict[str, list[str]], sd: bool = False
) -> tuple[dict[str, int], dict[str, int], list[str]]:
    """Count the msr targets and the special instructions; return them with the problems found on the way."""
    writes: dict[str, int] = {}
    special: dict[str, int] = {}
    problems = []
    for name, body in code.items():
        for instruction in body:
            mnemonic = instruction.split()[0] if instruction else ''
            if mnemonic == 'msr':
                target = instruction.split()[1].rstrip(',')
                writes[target] = writes.get(target, 0) + 1
            if mnemonic in FORBIDDEN_MNEMONICS:
                problems.append(f'{name}: forbidden instruction {instruction}')
            if mnemonic in SPECIAL:
                special[mnemonic] = special.get(mnemonic, 0) + 1
            device = DEVICE_IMMEDIATE.search(instruction)
            if device and 0x5000 <= int(device.group(1), 16) < 0x8000 and int(device.group(1), 16) != 0x7000:
                high = int(device.group(1), 16)
                if (
                    sd
                    and name in SD_FUNCTIONS
                    and (high in SD_CONSTANTS or (high == 0x700B and name != SD_FUNCTIONS[0]))
                ):
                    continue
                problems.append(f'{name}: device address immediate in code: {instruction}')
        if sd:
            problems += controller_page_immediates(name, body)
            if name in SD_CONTROLLER_HOLDERS:
                problems += controller_uses(name, body)
    return writes, special, problems


def inspect_t1(code: dict[str, list[str]], prefix: str = 'switch_t1_') -> list[str]:
    """Return what is wrong with a raw access pair: one instruction each, called only by the gate.

    prefix is switch_t1_ for T1, switch_t1v3_ for T1 v3 and switch_t2_ for T2.
    """
    gate, call_pattern = {
        'switch_t1_': (T1_GATE, T1_CALL),
        'switch_t1v3_': (T1V3_GATE, T1V3_CALL),
        'switch_t2_': (T2_GATE, T2_CALL),
        'switch_t3_': (T3_GATE, T3_CALL),
        'switch_t4a1_': (T4A1_GATE, T4A1_CALL),
    }[prefix]
    problems = []
    write32, read32 = code.get(f'{prefix}write32'), code.get(f'{prefix}read32')
    if write32 is None or not T1_WRITE32_BODY.match('\n'.join(write32)):
        problems.append(f'{prefix}write32 is not a single store and a return')
    if read32 is None or not READ32_BODY.match('\n'.join(read32)):
        problems.append(f'{prefix}read32 is not a single load and a return')
    for name, body in code.items():
        if name == gate:
            continue
        problems += [
            f'{name}: calls {call.group(1)} outside {gate}' for line in body if (call := call_pattern.search(line))
        ]
    if not any(call_pattern.search(line) for line in code.get(gate, [])):
        problems.append(f'{gate} does not reach the raw accesses')
    return problems


def inspect_read_only(
    code: dict[str, list[str]],
    gate: str,
    raw: str,
    call: re.Pattern[str],
    holders: tuple[str, ...],
    body: re.Pattern[str] = READ32_BODY,
) -> list[str]:
    """Return what is wrong with a stage's device reads: one load, one caller, and no store on any address path."""
    problems = []
    read32 = code.get(raw)
    if read32 is None or not body.match('\n'.join(read32)):
        problems.append(f'{raw} is not a single {"halfword " if body is READ16_BODY else ""}load and a return')
    for function, body in code.items():
        if function != gate:
            problems += [f'{function}: calls {raw} outside {gate}' for line in body if call.search(line)]
    if not any(call.search(line) for line in code.get(gate, [])):
        problems.append(f'{gate} does not reach the raw read')
    for function in (gate, *holders):
        for line in code.get(function, []):
            if STORE.match(line) and not STACK_STORE.search(line):
                problems.append(f'{function}: a store that is not a stack save: {line}')
            if function != gate and STORE.match(line):
                problems.append(f'{function}: holds a store: {line}')
    return problems


def inspect_t1r(code: dict[str, list[str]]) -> list[str]:
    return inspect_read_only(code, T1R_GATE, T1R_RAW, T1R_CALL, T1R_ADDRESS_HOLDERS)


def inspect_t1t(code: dict[str, list[str]]) -> list[str]:
    return inspect_read_only(code, T1T_GATE, T1T_RAW, T1T_CALL, T1T_ADDRESS_HOLDERS)


def inspect_s2(code: dict[str, list[str]]) -> list[str]:
    """Both raw reads: a 32 bit word load and a 16 bit halfword load, each one instruction, each called only by the gate."""
    return inspect_read_only(code, S2_GATE, S2_RAW, S2_CALL, S2_ADDRESS_HOLDERS) + inspect_read_only(
        code, S2_GATE, S2_RAW16, S2_CALL16, S2_ADDRESS_HOLDERS, READ16_BODY
    )


def inspect_t4a1r(code: dict[str, list[str]]) -> list[str]:
    problems = inspect_read_only(code, T4A1R_GATE, T4A1R_RAW, T4A1R_CALL, T4A1R_ADDRESS_HOLDERS)
    gate = '\n'.join(code.get(T4A1R_GATE, []))
    if '<switch_t4a1r_may_read>' not in gate:
        problems.append(f'{T4A1R_GATE} does not call switch_t4a1r_may_read')
    return problems


def inspect_t4r(code: dict[str, list[str]]) -> list[str]:
    return inspect_read_only(code, T4R_GATE, T4R_RAW, T4R_CALL, T4R_ADDRESS_HOLDERS)


def inspect_t3r(code: dict[str, list[str]]) -> list[str]:
    return inspect_read_only(code, T3R_GATE, T3R_RAW, T3R_CALL, T3R_ADDRESS_HOLDERS)


def inspect_image(  # noqa: PLR0913
    flat: bytes,
    *,
    t1v3: bool = False,
    t1t: bool = False,
    t2: bool = False,
    s2: bool = False,
    t4r: bool = False,
    t3r: bool = False,
    t3: bool = False,
    t4a1: bool = False,
    t4a1r: bool = False,
    t3w: bool = False,
) -> list[str]:
    """Return what is wrong with the linked flat image: the register addresses it holds as data, each once."""
    if not (t1v3 or t1t or t2 or s2 or t4r or t3r or t3 or t4a1 or t4a1r):
        return []
    name, pages, listed = (
        ('T1 v3', T1V3_PAGES, T1V3_ADDRESSES)
        if t1v3
        else ('T2', T1V3_PAGES, T1V3_ADDRESSES)
        if t2
        else ('D0-S v2', S2_PAGES, S2_ADDRESSES)
        if s2
        else ('T4-R', T4R_PAGES, T4R_ADDRESSES)
        if t4r
        else ('T3-R', T3R_PAGES, T3R_ADDRESSES)
        if t3r
        else ('T3', T3_PAGES, T3_ADDRESSES)
        if t3
        else ('T4-A1', T4A1_PAGES, T4A1_ADDRESSES)
        if t4a1
        else ('T4-A1-R', T4A1R_PAGES, T4A1R_ADDRESSES)
        if t4a1r
        else ('T1-T', T1T_PAGES, T1T_ADDRESSES)
    )
    if t3w:
        name, pages, listed = 'T3-W', (*pages, T3W_PAGE), listed | T3W_ADDRESSES
    found = [
        word
        for offset in range(0, len(flat) - 3, 4)
        if any(low <= (word := int.from_bytes(flat[offset : offset + 4], 'little')) < high for low, high in pages)
    ]
    problems = [
        f'{name} image holds the address {word:#x}, which is not listed' for word in sorted(set(found) - listed)
    ]
    problems += [f'{name} image lacks the listed address {word:#x}' for word in sorted(listed - set(found))]
    problems += [
        f'{name} image holds {word:#x} {found.count(word)} times'
        for word in sorted(set(found))
        if found.count(word) > 1
    ]
    return problems


def inspect_disassembly(  # noqa: C901, PLR0913
    disassembly: str,
    sd: bool = False,
    *,
    t1: bool = False,
    t1r: bool = False,
    t1v3: bool = False,
    t1t: bool = False,
    t2: bool = False,
    s2: bool = False,
    t4r: bool = False,
    t3r: bool = False,
    t3: bool = False,
    t4a1: bool = False,
    t4a1r: bool = False,
    t4a3: bool = False,
    t3w: bool = False,
) -> list[str]:
    code = functions(disassembly)
    writes, special, problems = count_instructions(code, sd)
    # C2 parks the core between status samples: one more event stream setup and one more wfe than the loader's exit wait.
    extra_writes, extra_special = ({'CNTKCTL_EL1': 1}, {'wfe': 1}) if t4a3 else ({}, {})
    for target, count in writes.items():
        if target not in WRITES:
            problems.append(f'unreviewed system register write: msr {target} ({count}x)')
        elif count != WRITES[target][1] + extra_writes.get(target, 0):
            problems.append(f'msr {target} appears {count}x, the review lists {WRITES[target][1] + extra_writes.get(target, 0)}')
    problems += [f'{target} is listed as a write but absent from the code' for target in WRITES if target not in writes]
    for mnemonic, count in special.items():
        if count != SPECIAL[mnemonic] + extra_special.get(mnemonic, 0):
            problems.append(f'{mnemonic} appears {count}x, the review lists {SPECIAL[mnemonic] + extra_special.get(mnemonic, 0)}')
    problems += [f'{mnemonic} is listed but absent from the code' for mnemonic in SPECIAL if mnemonic not in special]
    read32 = code.get('switch_diag_read32')
    if read32 is None or not READ32_BODY.match('\n'.join(read32)):
        problems.append('switch_diag_read32 is not a single load and a return')
    if t1:
        problems += inspect_t1(code)
    if t1r:
        problems += inspect_t1r(code)
    if t1v3:
        problems += inspect_t1(code, 'switch_t1v3_')
    if t1t:
        problems += inspect_t1t(code)
    if t2:
        problems += inspect_t1(code, 'switch_t2_')
    if s2:
        problems += inspect_s2(code)
    if t4r:
        problems += inspect_t4r(code)
    if t3r:
        problems += inspect_t3r(code)
    if t3:
        problems += inspect_t1(code, 'switch_t3_')
        gate = '\n'.join(code.get(T3_GATE, []))
        problems += [
            f'{T3_GATE} does not call {check}'
            for check in ('switch_t3_may_read', 'switch_t3_may_write')
            if f'<{check}>' not in gate
        ]
    if t4a1r:
        problems += inspect_t4a1r(code)
    if t4a1:
        problems += inspect_t1(code, 'switch_t4a1_')
        gate = '\n'.join(code.get(T4A1_GATE, []))
        problems += [
            f'{T4A1_GATE} does not call {check}'
            for check in ('switch_t4a1_may_read', 'switch_t4a1_may_write')
            if f'<{check}>' not in gate
        ]
    return problems


def report() -> str:
    lines = ['CPU system register writes (llvm-objdump names):']
    lines += [f'  msr {name:<15} x{count}  {why}' for name, (why, count) in WRITES.items()]
    lines += ['Other instructions of note: ' + ', '.join(f'{m} x{n}' for m, n in SPECIAL.items())]
    return '\n'.join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--map', required=True, type=Path)
    parser.add_argument('--disassembly', required=True, type=Path)
    parser.add_argument('--report', type=Path)
    parser.add_argument('--sd', action='store_true', help='the D1 image: the SD reference validator is linked')
    parser.add_argument('--t1', action='store_true', help='the T1 image: the I2C1 check is linked')
    parser.add_argument('--t1r', action='store_true', help='the T1-R image: the read-only clock check is linked')
    parser.add_argument('--t1v3', action='store_true', help='the T1 v3 image: the divisor test is linked')
    parser.add_argument('--t1t', action='store_true', help='the T1-T image: the timing register reads are linked')
    parser.add_argument('--t2', action='store_true', help='the T2 image: the divisor write and one TMP451 conversion are linked')
    parser.add_argument('--s2', action='store_true', help='the D0-S v2 image: the CAR and SDMMC1 reads are linked')
    parser.add_argument('--t4r', action='store_true', help='the T4-R image: the four TKE register reads are linked')
    parser.add_argument('--t3r', action='store_true', help='the T3-R image: the 21 fan state register reads are linked')
    parser.add_argument('--t3', action='store_true', help='the T3 image: the fan state reads and six reviewed writes are linked')
    parser.add_argument('--t3w', action='store_true', help='with --t3: the T3-W image, which adds the reset timer and its six TKE words')
    parser.add_argument('--t4a1', action='store_true', help='the T4-A1 image: five timer reads and six reviewed writes are linked')
    parser.add_argument('--t4a1r', action='store_true', help='the T4-A1-R image: five timer reads and no store are linked')
    args = parser.parse_args()
    flags = {
        'sd': args.sd, 't1': args.t1, 't1r': args.t1r, 't1v3': args.t1v3, 't1t': args.t1t, 't2': args.t2, 's2': args.s2,
        't4r': args.t4r, 't3r': args.t3r, 't3': args.t3, 't4a1': args.t4a1, 't4a1r': args.t4a1r,
        't3w': args.t3w,
    }  # fmt: skip
    problems = inspect_map(args.map.read_text(), **flags) + inspect_disassembly(args.disassembly.read_text(), **flags)
    if args.report:
        args.report.write_text('\n'.join(problems or ['D0 loader inspection passed']) + '\n' + report() + '\n')
    if problems:
        print('\n'.join(problems), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
