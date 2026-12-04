// kits/SwitchFan: the union allowlist for a fan control loader. What is allowed is listed; everything else is refused.
#include "kits/SwitchFan/SwitchFanAllowlist.h"

#include <gtest/gtest.h>

#include <set>

namespace {
constexpr uint32_t kPwm = 0x7000a010u;
constexpr uint32_t kRailOut = 0x6000d020u;
constexpr uint32_t kPad = 0x7000320cu;
constexpr uint32_t kVbusPad = 0x700031a8u;
constexpr uint32_t kTachIn = 0x6000d438u;

std::set<uint32_t> writable()
{
    std::set<uint32_t> out;
    for (const auto &r : switch_fanb_regs)
        if (r.mode & SWITCH_FANB_W)
            out.insert(r.address);
    return out;
}
}  // namespace

TEST(SwitchFanAllowlist, TheTableHasThirtyOneDistinctAlignedAddresses)
{
    std::set<uint32_t> seen;
    for (const auto &r : switch_fanb_regs) {
        EXPECT_EQ(r.address & 3u, 0u) << std::hex << r.address;
        if (r.address != 0x7000c004u)  // I2C1 CMD_ADDR0 is the one write only word, as in T2
            EXPECT_NE(r.mode & SWITCH_FANB_R, 0u) << std::hex << r.address;
        seen.insert(r.address);
    }
    EXPECT_EQ(seen.size(), SWITCH_FANB_REG_COUNT);
}

TEST(SwitchFanAllowlist, OnlyAListedAddressReadsAndEveryNeighbourIsRefused)
{
    std::set<uint32_t> listed;
    for (const auto &r : switch_fanb_regs)
        if (r.mode & SWITCH_FANB_R)
            listed.insert(r.address);
    size_t reads = 0;
    for (const auto &r : switch_fanb_regs) {
        for (int32_t d = -0x80; d <= 0x80; d += 4) {
            const uint32_t a = r.address + static_cast<uint32_t>(d);
            const bool want = listed.count(a) != 0;
            EXPECT_EQ(switch_fanb_may_read(a), want) << std::hex << a;
            reads += switch_fanb_may_read(a) ? 1 : 0;
        }
        EXPECT_FALSE(switch_fanb_may_read(r.address + 1)) << std::hex << r.address;  // unaligned
        EXPECT_FALSE(switch_fanb_may_read(r.address + 2));
    }
    EXPECT_GT(reads, 0u);
}

TEST(SwitchFanAllowlist, TheRegionsNextToTheFanPathAreRefused)
{
    const uint32_t refused[] = {
        0x60005100u, 0x60005108u, 0x6000510cu,  // TKE WDT0 config, command, unlock
        0x60005060u,                            // TKE timer 5 PTV
        0x7000c400u, 0x7000c500u, 0x7000d000u,  // I2C2, I2C3, I2C5 (the PMIC bus)
        0x7000e400u, 0x7000e450u, 0x7000e4e8u,  // PMC around NO_IOPOWER and PWR_DET_VAL
        0x7000a000u, 0x7000a014u,               // PWM CSR_0 and CSR_2
        0x6000d030u, 0x6000d730u, 0x6000d8f0u,  // other GPIO banks
        0x70003000u, 0x700031a4u, 0x700031acu,  // pinmux neighbours of the VBUS pad
        0x60006000u, 0x60006008u, 0x60006014u,  // CAR neighbours
        0x00000000u, 0xffffffffu, 0x50000000u, 0x80000000u,
    };
    for (uint32_t a : refused) {
        EXPECT_FALSE(switch_fanb_may_read(a)) << std::hex << a;
        EXPECT_FALSE(switch_fanb_may_write(a, 0)) << std::hex << a;
        EXPECT_FALSE(switch_fanb_may_write(a, 1)) << std::hex << a;
    }
}

TEST(SwitchFanAllowlist, OnlyTheEightWritableAddressesTakeAnyValueAtAll)
{
    const std::set<uint32_t> want = {kPwm, kPad, kRailOut, 0x7000c000u, 0x7000c004u, 0x7000c00cu, 0x7000c06cu, 0x7000c08cu};
    EXPECT_EQ(writable(), want);
    for (const auto &r : switch_fanb_regs) {
        if (r.mode & SWITCH_FANB_W)
            continue;
        for (uint32_t v : {0u, 1u, 0x20u, 0x81000000u, 0xffffffffu})
            EXPECT_FALSE(switch_fanb_may_write(r.address, v)) << std::hex << r.address;
    }
}

TEST(SwitchFanAllowlist, TheVbusPadAndTheTachometerAreReadOnlyForEveryValue)
{
    for (uint32_t v = 0; v < 0x10000u; ++v) {
        ASSERT_FALSE(switch_fanb_may_write(kVbusPad, v));
        ASSERT_FALSE(switch_fanb_may_write(kTachIn, v));
    }
    for (int bit = 0; bit < 32; ++bit) {
        EXPECT_FALSE(switch_fanb_may_write(kVbusPad, 1u << bit));
        EXPECT_FALSE(switch_fanb_may_write(kTachIn, 1u << bit));
    }
    EXPECT_TRUE(switch_fanb_may_read(kVbusPad));
    EXPECT_TRUE(switch_fanb_may_read(kTachIn));
}

TEST(SwitchFanAllowlist, ThePwmTakesTheFourCurveWordsAndNothingElse)
{
    std::set<uint32_t> ok;
    for (uint32_t v = 0; v < 0x10000u; ++v)  // low half: no word of ours has any
        if (switch_fanb_may_write(kPwm, v))
            ok.insert(v);
    for (uint32_t hi = 0; hi < 0x10000u; ++hi)
        for (uint32_t lo : {0u, 1u, 0xffffu})
            if (switch_fanb_may_write(kPwm, hi << 16 | lo))
                ok.insert(hi << 16 | lo);
    EXPECT_EQ(ok, (std::set<uint32_t>{0x81000000u, 0x80b90000u, 0x80a00000u, 0x80860000u}));
    EXPECT_FALSE(switch_fanb_may_write(kPwm, 0x80000000u));  // 236, past the top step
    EXPECT_FALSE(switch_fanb_may_write(kPwm, 0x80ec0000u));  // duty 0 with the enable bit set: not hekate's off word
}

TEST(SwitchFanAllowlist, TheRailTakesOnOrOffAndNoOtherBank)
{
    std::set<uint32_t> ok;
    for (uint32_t v = 0; v < 0x10000u; ++v)
        if (switch_fanb_may_write(kRailOut, v))
            ok.insert(v);
    for (int bit = 0; bit < 32; ++bit)
        if (switch_fanb_may_write(kRailOut, 1u << bit))
            ok.insert(1u << bit);
    EXPECT_EQ(ok, (std::set<uint32_t>{0x00u, 0x20u}));
    EXPECT_FALSE(switch_fanb_may_write(kRailOut, 0xffffffffu));
    EXPECT_FALSE(switch_fanb_may_write(kRailOut, 0x21u));
    EXPECT_FALSE(switch_fanb_may_write(kRailOut, 0x30u));
}

TEST(SwitchFanAllowlist, ThePadTakesItsRouteOrItsParkAndTheI2cTakesTheT2Words)
{
    std::set<uint32_t> pad;
    for (uint32_t v = 0; v < 0x10000u; ++v)
        if (switch_fanb_may_write(kPad, v))
            pad.insert(v);
    EXPECT_EQ(pad, (std::set<uint32_t>{0x01u, 0x74u}));
    auto count = [](uint32_t address) {
        size_t n = 0;
        for (uint32_t v = 0; v < 0x10000u; ++v)
            n += switch_fanb_may_write(address, v) ? 1 : 0;
        return n;
    };
    EXPECT_EQ(count(0x7000c004u), 2u);
    EXPECT_EQ(count(0x7000c00cu), 10u);
    EXPECT_EQ(count(0x7000c000u), 6u);
    EXPECT_EQ(count(0x7000c08cu), 2u);
    EXPECT_FALSE(switch_fanb_may_write(0x7000c004u, 0x9au));  // another device address on the bus
    EXPECT_FALSE(switch_fanb_may_write(0x7000c00cu, 0x04u));  // a TMP451 register the plan never selects
    EXPECT_TRUE(switch_fanb_may_write(0x7000c06cu, 0x00ff0001u));
    EXPECT_FALSE(switch_fanb_may_write(0x7000c06cu, 0x00050001u));
}
