// T3-W's timer sequences through T3's own allowlist: every write they make is one the gate lets through, nothing else is, and a
// run that cannot read the timer as idle, armed or stopped does not go on as if it had.
#include <gtest/gtest.h>

#include <map>
#include <vector>

extern "C" {
#include "../t3.h"
#include "../t3w.h"
}

namespace {
struct Timer {
    std::map<unsigned, uint32_t> reg;
    std::vector<std::pair<unsigned, uint32_t>> writes;
    bool refuse_start = false;   // START does not make STATUS active
    uint32_t start_status = 0x771;
    bool garble_config = false;  // CONFIG reads back another word
    unsigned stop_works_on = 1;  // the attempt on which the stop takes
    unsigned unlocks = 0;
    bool unlocked = false;
    bool gate_ok = true;
    uint32_t read_of(unsigned r) { return reg[r]; }
};

uint32_t bus_read(void *c, unsigned r)
{
    auto *t = static_cast<Timer *>(c);
    if (!switch_t3_may_read(r, T3_WIDTH))
        t->gate_ok = false;
    return t->reg[r];
}

void bus_write(void *c, unsigned r, uint32_t v)
{
    auto *t = static_cast<Timer *>(c);
    if (!switch_t3_may_write(r, v))
        t->gate_ok = false;
    t->writes.emplace_back(r, v);
    if (r == T3W_WDT_UNLOCK) {
        t->unlocked = v == SWITCH_T3W_UNLOCK_WORD;
        ++t->unlocks;
    } else if (r == T3W_TMR5_PTV) {
        t->reg[r] = v;
    } else if (r == T3W_WDT_CONFIG) {
        t->reg[r] = t->garble_config ? v ^ 0x10 : v;
    } else if (r == T3W_WDT_COMMAND && v == SWITCH_T3W_START_WORD && !t->refuse_start) {
        t->reg[T3W_WDT_STATUS] = t->start_status;
    } else if (r == T3W_WDT_COMMAND && v == SWITCH_T3W_DISABLE_WORD && t->unlocked && t->unlocks >= t->stop_works_on) {
        t->reg[T3W_WDT_STATUS] = 0x740;
    }
}

struct switch_t3w_bus bus_of(Timer &t) { return {&t, bus_read, bus_write}; }
}  // namespace

TEST(T3wWdt, ArmWritesPtvConfigStartInThatOrderAndNothingElse)
{
    Timer t;
    const auto bus = bus_of(t);
    EXPECT_EQ(switch_t3w_wdt_arm(&bus), 1);
    ASSERT_EQ(t.writes.size(), 3u);
    EXPECT_EQ(t.writes[0], std::make_pair((unsigned)T3W_TMR5_PTV, 0xc003d090u));
    EXPECT_EQ(t.writes[1], std::make_pair((unsigned)T3W_WDT_CONFIG, 0x00008285u));
    EXPECT_EQ(t.writes[2], std::make_pair((unsigned)T3W_WDT_COMMAND, 1u));
    EXPECT_TRUE(t.gate_ok);
}

TEST(T3wWdt, TheConfigWordIsC2sAndTheFourthExpiryIsTheWindowPlusMargin)
{
    EXPECT_EQ(SWITCH_T3W_CONFIG_WORD, 0x00008285u);
    EXPECT_EQ(SWITCH_T3W_PERIOD, switch_t3w_period(SWITCH_T3W_WINDOW_S));
}

TEST(T3wWdt, ATimerThatIsNotIdleIsNotTouched)
{
    for (unsigned r : {(unsigned)T3W_TMR5_PTV, (unsigned)T3W_TMR7_PTV, (unsigned)T3W_WDT_CONFIG, (unsigned)T3W_WDT_STATUS}) {
        Timer t;
        t.reg[r] = 1;
        const auto bus = bus_of(t);
        EXPECT_EQ(switch_t3w_wdt_arm(&bus), 0) << r;
        EXPECT_TRUE(t.writes.empty()) << r;
    }
}

TEST(T3wWdt, ANoStatusAfterStartStopsTheTimerAndReportsNotArmed)
{
    Timer t;
    t.refuse_start = true;
    const auto bus = bus_of(t);
    EXPECT_EQ(switch_t3w_wdt_arm(&bus), 0);
    EXPECT_EQ(t.writes.back(), std::make_pair((unsigned)T3W_TMR5_PTV, 0u));
    EXPECT_EQ(t.reg[T3W_TMR5_PTV], 0u);
}

TEST(T3wWdt, AConfigReadbackThatDiffersNeverStartsTheTimer)
{
    Timer t;
    t.garble_config = true;
    const auto bus = bus_of(t);
    EXPECT_EQ(switch_t3w_wdt_arm(&bus), 0);
    for (const auto &w : t.writes)
        EXPECT_FALSE(w.first == T3W_WDT_COMMAND && w.second == SWITCH_T3W_START_WORD);
}

TEST(T3wWdt, StatusWithAnUnknownBitOrAllOnesIsNotArmed)
{
    for (uint32_t status : {0x00100771u, 0xffffffffu}) {
        Timer t;
        t.start_status = status;
        const auto bus = bus_of(t);
        EXPECT_EQ(switch_t3w_wdt_arm(&bus), 0) << status;
        EXPECT_EQ(t.writes.back(), std::make_pair((unsigned)T3W_TMR5_PTV, 0u));
    }
}

TEST(T3wWdt, StopIsUnlockDisableZeroAndReadsIdle)
{
    Timer t;
    const auto bus = bus_of(t);
    ASSERT_EQ(switch_t3w_wdt_arm(&bus), 1);
    t.writes.clear();
    t.unlocks = 0;
    EXPECT_EQ(switch_t3w_wdt_stop(&bus), 1);
    ASSERT_EQ(t.writes.size(), 3u);
    EXPECT_EQ(t.writes[0], std::make_pair((unsigned)T3W_WDT_UNLOCK, 0xc45au));
    EXPECT_EQ(t.writes[1], std::make_pair((unsigned)T3W_WDT_COMMAND, 2u));
    EXPECT_EQ(t.writes[2], std::make_pair((unsigned)T3W_TMR5_PTV, 0u));
    EXPECT_TRUE(t.gate_ok);
}

TEST(T3wWdt, StopTriesThreeTimesAndNoMoreThanThree)
{
    Timer t;
    const auto bus = bus_of(t);
    ASSERT_EQ(switch_t3w_wdt_arm(&bus), 1);
    t.writes.clear();
    t.unlocks = 0;
    t.stop_works_on = 99;
    EXPECT_EQ(switch_t3w_wdt_stop(&bus), 0);
    EXPECT_EQ(t.writes.size(), 9u);
}

TEST(T3wWdt, StopSucceedsOnALaterAttemptAndThenSendsNoMore)
{
    Timer t;
    const auto bus = bus_of(t);
    ASSERT_EQ(switch_t3w_wdt_arm(&bus), 1);
    t.writes.clear();
    t.unlocks = 0;
    t.stop_works_on = 2;
    EXPECT_EQ(switch_t3w_wdt_stop(&bus), 1);
    EXPECT_EQ(t.writes.size(), 6u);
}

TEST(T3wGate, RefusesWhatTheSequencesDoNotUse)
{
    EXPECT_EQ(switch_t3_may_read(T3W_WDT_COMMAND, T3_WIDTH), 0);
    EXPECT_EQ(switch_t3_may_read(T3W_WDT_UNLOCK, T3_WIDTH), 0);
    EXPECT_EQ(switch_t3_may_read(T3W_WDT_STATUS, 16), 0);
    EXPECT_EQ(switch_t3_may_read(T3W_REG_END, T3_WIDTH), 0);
    EXPECT_EQ(switch_t3_may_write(T3W_WDT_CONFIG, 0x00000285u), 0);  // no reset bit
    EXPECT_EQ(switch_t3_may_write(T3W_WDT_CONFIG, 0x0000c285u), 0);  // more action bits
    EXPECT_EQ(switch_t3_may_write(T3W_WDT_CONFIG, 0x00008785u), 0);  // C1's period
    EXPECT_EQ(switch_t3_may_write(T3W_WDT_STATUS, 0), 0);
    EXPECT_EQ(switch_t3_may_write(T3W_WDT_COMMAND, 3u), 0);
    EXPECT_EQ(switch_t3_may_write(T3W_TMR7_PTV, 0), 0);
    EXPECT_EQ(switch_t3_may_write(T3W_TMR5_PTV, 0x80000000u), 0);
}

TEST(T3wGate, TheSixTimerAddressesAreC1AndC2sAndT3sStateReadsStayBelowThem)
{
    EXPECT_EQ(switch_t3_address(T3W_TMR5_PTV), 0x60005060u);
    EXPECT_EQ(switch_t3_address(T3W_TMR7_PTV), 0x60005070u);
    EXPECT_EQ(switch_t3_address(T3W_WDT_CONFIG), 0x60005100u);
    EXPECT_EQ(switch_t3_address(T3W_WDT_STATUS), 0x60005104u);
    EXPECT_EQ(switch_t3_address(T3W_WDT_COMMAND), 0x60005108u);
    EXPECT_EQ(switch_t3_address(T3W_WDT_UNLOCK), 0x6000510cu);
    EXPECT_EQ((unsigned)T3W_TMR5_PTV, (unsigned)T3_REG_COUNT);
    EXPECT_EQ(switch_t3_address(T3W_REG_END), 0u);
}
