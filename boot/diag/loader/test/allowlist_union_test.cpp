// The union allowlist against the two real allowlists it unites, over a wide set of values: it allows what T2 and T3 allow, and the only
// extra words are the two curve duties T3 never wrote.
#include <gtest/gtest.h>

#include <set>
#include <vector>

extern "C" {
#include "../t2_regs.h"
#include "../t3.h"
}
#include "kits/SwitchFan/SwitchFanAllowlist.h"

namespace {
std::vector<uint32_t> values()
{
    std::vector<uint32_t> v;
    for (uint32_t i = 0; i < 0x10000u; ++i)
        v.push_back(i);
    for (uint32_t hi = 0; hi < 0x10000u; ++hi)
        for (uint32_t lo : {0u, 1u, 0xffffu})
            v.push_back(hi << 16 | lo);
    for (int b = 0; b < 32; ++b)
        v.push_back(1u << b);
    v.push_back(0xffffffffu);
    return v;
}
}  // namespace

TEST(AllowlistUnion, ForEveryT2RegisterTheUnionAllowsExactlyWhatT2Allows)
{
    const auto vs = values();
    for (unsigned reg = 0; reg < T2_HW_REG_COUNT; ++reg) {
        const uint32_t a = switch_t2_address(reg);
        EXPECT_EQ(switch_fanb_may_read(a), switch_t2_may_read(reg) != 0) << reg;
        for (uint32_t v : vs)
            EXPECT_EQ(switch_fanb_may_write(a, v), switch_t2_may_write(reg, v) != 0) << reg;
    }
}

TEST(AllowlistUnion, ForEveryT3RegisterTheUnionAllowsWhatT3AllowsAndOnlyTwoPwmWordsMore)
{
    const auto vs = values();
    for (unsigned reg = 0; reg < T3_REG_COUNT; ++reg) {
        const uint32_t a = switch_t3_address(reg);
        EXPECT_EQ(switch_fanb_may_read(a), switch_t3_may_read(reg, T3_WIDTH) != 0) << reg;
        std::set<uint32_t> extra;
        for (uint32_t v : vs) {
            const bool t3 = switch_t3_may_write(reg, v) != 0;
            const bool uni = switch_fanb_may_write(a, v) != 0;
            EXPECT_TRUE(!t3 || uni) << reg << " " << v;  // nothing T3 wrote is lost
            if (uni && !t3)
                extra.insert(v);
        }
        if (reg == T3_PWM_CSR_1)
            EXPECT_EQ(extra, (std::set<uint32_t>{0x80a00000u, 0x80860000u}));
        else
            EXPECT_TRUE(extra.empty()) << reg;
    }
}

TEST(AllowlistUnion, TheT2AndT3RegistersThatShareAnAddressAgreeOnItsMode)
{
    for (unsigned r2 = 0; r2 < T2_HW_REG_COUNT; ++r2)
        for (unsigned r3 = 0; r3 < T3_REG_COUNT; ++r3)
            if (switch_t2_address(r2) == switch_t3_address(r3))
                for (uint32_t v : {0u, 1u, 0xffffffffu})
                    EXPECT_EQ(switch_t2_may_write(r2, v) != 0, switch_t3_may_write(r3, v) != 0);
}
