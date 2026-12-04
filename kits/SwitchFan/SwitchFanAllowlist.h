#ifndef SWITCH_FAN_ALLOWLIST_H
#define SWITCH_FAN_ALLOWLIST_H

#include "kits/SwitchFan/SwitchFan.h"

// The one allowlist a fan control loader would use: the union of T2's 13 registers (the TMP451 over I2C1) and T3's 20 (the
// fan PWM, the 5 V rail, the tachometer and their guards), the two CAR words they share counted once. Reads are by exact
// address, 32 bit. A write needs its address to be writable and its value to be one of the listed words. Nothing is
// derived from a caller's value, so a bad duty or a stray address cannot widen it. No register access here.
// A caller still owns the count limits (one divisor write, the 15 s rail limit); this table only says what may be asked.
#define SWITCH_FANB_R 1u
#define SWITCH_FANB_W 2u

struct switch_fanb_reg {
    uint32_t address;
    uint32_t mode;
};

#define SWITCH_FANB_REG_COUNT 31u

static const struct switch_fanb_reg switch_fanb_regs[SWITCH_FANB_REG_COUNT] = {
    {0x60006004u, SWITCH_FANB_R},  // CAR RST_DEVICES_L
    {0x60006010u, SWITCH_FANB_R},  // CAR CLK_OUT_ENB_L
    {0x60006124u, SWITCH_FANB_R},  // CAR CLK_SOURCE_I2C1
    {0x600060a0u, SWITCH_FANB_R},  // CAR PLLP_BASE
    {0x7000c000u, SWITCH_FANB_R | SWITCH_FANB_W},  // I2C1 CNFG
    {0x7000c004u, SWITCH_FANB_W},                  // I2C1 CMD_ADDR0
    {0x7000c00cu, SWITCH_FANB_R | SWITCH_FANB_W},  // I2C1 CMD_DATA1
    {0x7000c01cu, SWITCH_FANB_R},                  // I2C1 STATUS
    {0x7000c068u, SWITCH_FANB_R},                  // I2C1 INT_STATUS
    {0x7000c06cu, SWITCH_FANB_R | SWITCH_FANB_W},  // I2C1 CLK_DIVISOR
    {0x7000c08cu, SWITCH_FANB_R | SWITCH_FANB_W},  // I2C1 CONFIG_LOAD
    {0x7000c094u, SWITCH_FANB_R},                  // I2C1 TIMING_0
    {0x7000c098u, SWITCH_FANB_R},                  // I2C1 TIMING_1
    {0x7000a010u, SWITCH_FANB_R | SWITCH_FANB_W},  // PWM CSR_1
    {0x7000320cu, SWITCH_FANB_R | SWITCH_FANB_W},  // pinmux LCD_GPIO2 (the fan PWM pad)
    {0x700031ecu, SWITCH_FANB_R},                  // pinmux CAM1_PWDN
    {0x7000304cu, SWITCH_FANB_R},                  // pinmux SATA_LED_ACTIVE
    {0x700031a8u, SWITCH_FANB_R},                  // pinmux USB_VBUS_EN0, never written
    {0x6000d000u, SWITCH_FANB_R},                  // GPIO A CNF
    {0x6000d010u, SWITCH_FANB_R},                  // GPIO A OE
    {0x6000d020u, SWITCH_FANB_R | SWITCH_FANB_W},  // GPIO A OUT (A5 is the 5 V rail)
    {0x6000d700u, SWITCH_FANB_R},                  // GPIO CC CNF
    {0x6000d710u, SWITCH_FANB_R},                  // GPIO CC OE
    {0x6000d720u, SWITCH_FANB_R},                  // GPIO CC OUT
    {0x6000d408u, SWITCH_FANB_R},                  // GPIO S CNF
    {0x6000d418u, SWITCH_FANB_R},                  // GPIO S OE
    {0x6000d438u, SWITCH_FANB_R},                  // GPIO S IN (S7 is the tachometer)
    {0x6000d504u, SWITCH_FANB_R},                  // GPIO V CNF
    {0x6000d514u, SWITCH_FANB_R},                  // GPIO V OE
    {0x7000e444u, SWITCH_FANB_R},                  // PMC NO_IOPOWER
    {0x7000e4e4u, SWITCH_FANB_R},                  // PMC PWR_DET_VAL
};

static inline uint32_t switch_fanb_mode(uint32_t address)
{
    for (uint32_t i = 0; i < SWITCH_FANB_REG_COUNT; ++i)
        if (switch_fanb_regs[i].address == address)
            return switch_fanb_regs[i].mode;
    return 0;
}

static inline int switch_fanb_may_read(uint32_t address)
{
    return (switch_fanb_mode(address) & SWITCH_FANB_R) != 0;
}

// The duties the curve can ask for are 0, 51, 76 and 102 (Nyx's table); each is one PWM word.
static inline int switch_fanb_duty_word_ok(uint32_t value)
{
    return value == switch_fan_pwm_word(0) || value == switch_fan_pwm_word(51) || value == switch_fan_pwm_word(76) ||
           value == switch_fan_pwm_word(102);
}

static inline int switch_fanb_may_write(uint32_t address, uint32_t value)
{
    if (!(switch_fanb_mode(address) & SWITCH_FANB_W))
        return 0;
    switch (address) {
    case 0x7000a010u:  // PWM CSR_1
        return switch_fanb_duty_word_ok(value);
    case 0x7000320cu:  // LCD_GPIO2: routed to PWM, or parked as found
        return value == 0x00000001u || value == 0x00000074u;
    case 0x6000d020u:  // GPIO A OUT: A5 high, or all low
        return value == 0x00000020u || value == 0x00000000u;
    case 0x7000c004u:  // I2C1 CMD_ADDR0: TMP451 at 0x4c, write or read
        return value == 0x98u || value == 0x99u;
    case 0x7000c00cu:  // I2C1 CMD_DATA1: the TMP451 register pointers of T2
        return value == 0xfeu || value == 0x03u || value == 0x11u || value == 0x12u || value == 0x02u || value == 0x01u ||
               value == 0x10u || value == 0x00u || value == 0x15u || value == 0x0fu;
    case 0x7000c000u:  // I2C1 CNFG: one byte or two, write or read, without and with the go bit
        return value == 0x2800u || value == 0x2840u || value == 0x2a00u || value == 0x2a40u || value == 0x2802u ||
               value == 0x2a02u;
    case 0x7000c06cu:  // I2C1 CLK_DIVISOR: the one change T1 v3 made
        return value == 0x00ff0001u;
    case 0x7000c08cu:  // I2C1 CONFIG_LOAD: apply, or load a transfer
        return value == 0x01u || value == 0x25u;
    default:
        return 0;
    }
}

#endif
