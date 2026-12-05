// kernel/switch/diag/tally.h, the decisions of SwitchTally: the run's exits and crashes by name and by fault, the first
// and last crash, the fault most crashes share, the exits of backboardd and SpringBoard, and the two strip pages that
// show them; and the hooks and tally.c as text.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include "bazel/testing/source_text.h"
#include "xnu_tally_harness.h"

namespace {
struct Page {
    char text[8][XNU_TALLY_TEXT];
    std::string at(unsigned i) const
    {
        return text[i];
    }
};

xnu_tally_fault Fault(int signal, int exception, uint64_t pc, uint64_t lr = 0x19892eac4ull, uint64_t far = 0,
                      uint32_t esr = 0x82000005u, uint32_t slide = 0x1234000u)
{
    xnu_tally_fault f{};
    f.regs = true;
    f.signal = signal;
    f.exception = exception;
    f.code = 1;
    f.pc = pc;
    f.lr = lr;
    f.far = far;
    f.esr = esr;
    f.slide = slide;
    return f;
}

// An exit the hook sees, then the crash hook for the same process.
void Crash(const char *name, int pid, const xnu_tally_fault &f, uint64_t at_ms = 1000)
{
    xnu_tally_exit(name, pid, f.signal, 0, at_ms);
    xnu_tally_crash(name, pid, &f, at_ms);
}

Page PageOf(unsigned page, int bb = 0, int sb = 0)
{
    Page p{};
    xnu_tally_page(page, bb, sb, p.text);
    return p;
}

class Tally : public testing::Test {
protected:
    void SetUp() override
    {
        xnu_tally_reset();
        lim = xnu_tally_limits_get();
    }
    xnu_tally_limits lim{};
};
} // namespace

TEST_F(Tally, ExitsAndCrashesAreCountedPerNameAndInTotal)
{
    xnu_tally_exit("configd", 40, 0, 0, 100);
    xnu_tally_exit("configd", 41, 0, 1, 200);
    Crash("bluetoothd", 50, Fault(6, 0, 0x1976faac0ull));
    Crash("bluetoothd", 51, Fault(6, 0, 0x1976faac0ull));
    const auto totals = xnu_tally_totals_get();
    EXPECT_EQ(totals.exits, 4u);
    EXPECT_EQ(totals.crashes, 2u);
    EXPECT_EQ(totals.names, 2u);
    xnu_tally_counts n{};
    ASSERT_TRUE(xnu_tally_name("configd", &n));
    EXPECT_EQ(n.exits, 2u);
    EXPECT_EQ(n.crashes, 0u);
    EXPECT_EQ(n.last_code, 1);
    ASSERT_TRUE(xnu_tally_name("bluetoothd", &n));
    EXPECT_EQ(n.exits, 2u);
    EXPECT_EQ(n.crashes, 2u);
    EXPECT_EQ(n.last_signal, 6);
}

TEST_F(Tally, ANameIsKeptAtTheLengthTheKernelHasIt)
{
    xnu_tally_exit("com.apple.migrationpluginwrapper", 7, 0, 0, 1);
    xnu_tally_exit("com.apple.migrationplugin-other", 8, 0, 0, 2);
    xnu_tally_counts n{};
    ASSERT_TRUE(xnu_tally_name("com.apple.migrat", &n));
    EXPECT_EQ(n.exits, 2u);
}

TEST_F(Tally, WhatDoesNotFitTheTableIsCountedAsUnlistedAndNothingIsLost)
{
    for (unsigned i = 0; i < lim.names + 3; i++) {
        const std::string name = "proc" + std::to_string(i);
        xnu_tally_exit(name.c_str(), static_cast<int>(100 + i), 0, 0, i);
    }
    const auto totals = xnu_tally_totals_get();
    EXPECT_EQ(totals.names, lim.names);
    EXPECT_EQ(totals.other_exits, 3u);
    EXPECT_EQ(totals.exits, lim.names + 3);
    xnu_tally_counts n{};
    EXPECT_FALSE(xnu_tally_name("proc16", &n));
    const auto f = Fault(11, 1, 0x100000100ull);
    xnu_tally_crash("proc16", 116, &f, 5);
    EXPECT_EQ(xnu_tally_totals_get().other_crashes, 1u);
    EXPECT_EQ(xnu_tally_totals_get().crashes, 1u);
}

TEST_F(Tally, CrashesWithOneFaultAreOneSignatureAndCountTheDifferentNames)
{
    Crash("bluetoothd", 50, Fault(6, 0, 0x1976faac0ull));
    Crash("audiomxd", 51, Fault(6, 0, 0x1976faac0ull));
    Crash("audiomxd", 52, Fault(6, 0, 0x1976faac0ull));
    Crash("iconservicesagent", 53, Fault(11, 1, 0));
    EXPECT_EQ(xnu_tally_totals_get().signatures, 2u);
    uint32_t count = 0;
    unsigned names = 0;
    ASSERT_TRUE(xnu_tally_top(&count, &names));
    EXPECT_EQ(count, 3u);
    EXPECT_EQ(names, 2u);
}

TEST_F(Tally, ATieKeepsTheFirstSignature)
{
    Crash("a", 1, Fault(11, 1, 0x10));
    Crash("b", 2, Fault(6, 0, 0x20));
    const Page p = PageOf(1);
    EXPECT_NE(p.at(5).find("TOP X1 NAMES 1 a S11"), std::string::npos) << p.at(5);
}

TEST_F(Tally, SignaturesPastTheTableAreCounted)
{
    for (unsigned i = 0; i < lim.signatures + 2; i++) {
        Crash("x", static_cast<int>(10 + i), Fault(11, 1, 0x1000 + i));
    }
    EXPECT_EQ(xnu_tally_totals_get().signatures, lim.signatures);
    EXPECT_EQ(xnu_tally_totals_get().other_signatures, 2u);
    EXPECT_NE(PageOf(1).at(5).find(" MORE 2"), std::string::npos);
}

TEST_F(Tally, ACrashWithoutRegistersIsOneSignatureOfItsOwn)
{
    xnu_tally_fault none{};
    none.signal = 9;
    Crash("x", 10, none);
    Crash("y", 11, none);
    Crash("z", 12, Fault(9, 0, 0));
    EXPECT_EQ(xnu_tally_totals_get().signatures, 2u);
    EXPECT_NE(PageOf(1).at(4).find("NO REGISTERS"), std::string::npos);
}

TEST_F(Tally, TheWatchedProcessesAreNamedAsTheStripNamesThem)
{
    EXPECT_EQ(xnu_tally_watched("backboardd"), 0u);
    EXPECT_EQ(xnu_tally_watched("SpringBoard"), 1u);
    EXPECT_EQ(xnu_tally_watched("configd"), lim.watched);
    EXPECT_EQ(xnu_tally_watched("launchd"), lim.watched);
}

TEST_F(Tally, TheWatchedExitsKeepTheNewestThreeAndTheCrashMarksTheNewest)
{
    for (int i = 0; i < 5; i++) {
        xnu_tally_exit("SpringBoard", 30 + i, 0, i, 1000 + static_cast<uint64_t>(i));
    }
    uint32_t exits = 0, crashes = 0;
    int pid = 0;
    bool crash = true;
    xnu_tally_watch(1, &exits, &crashes, &pid, &crash);
    EXPECT_EQ(exits, 5u);
    EXPECT_EQ(pid, 34);
    EXPECT_FALSE(crash);
    xnu_tally_exit("SpringBoard", 40, 6, 0, 2000);
    const auto f = Fault(6, 0, 0x1976faac0ull);
    xnu_tally_crash("SpringBoard", 40, &f, 2000);
    xnu_tally_watch(1, &exits, &crashes, &pid, &crash);
    EXPECT_EQ(crashes, 1u);
    EXPECT_EQ(pid, 40);
    EXPECT_TRUE(crash);
    xnu_tally_watch(0, &exits, &crashes, &pid, &crash);
    EXPECT_EQ(exits, 0u);
    EXPECT_EQ(pid, 0);
}

TEST_F(Tally, TheLedgerPageHasTheTotalsTheNamesAndTheThreeCrashes)
{
    xnu_tally_exit("configd", 40, 0, 0, 100);
    Crash("bluetoothd", 50, Fault(6, 0, 0x1976faac0ull, 0x19892eac4ull, 0, 0x56000080u), 12300);
    Crash("audiomxd", 51, Fault(11, 1, 0, 0x1976faac0ull, 0x10, 0x82000005u), 45600);
    const Page p = PageOf(1);
    EXPECT_EQ(p.at(0), "CRASH 2 EXIT 3 NAMES 3 SLIDE 1234000 P2/3");
    EXPECT_EQ(p.at(1), "bluetoothd E1 C1 S6  audiomxd E1 C1 S11  configd E1 C0 X0");
    EXPECT_EQ(p.at(4), "FIRST 12S bluetoothd 50 S6 E0 C1 PC 1976FAAC0 LR 19892EAC4 ESR 56000080 FAR 0");
    EXPECT_EQ(p.at(5), "TOP X1 NAMES 1 bluetoothd S6 E0 C1 PC 1976FAAC0 LR 19892EAC4 ESR 56000080 FAR 0");
    EXPECT_EQ(p.at(6), "LAST 45S audiomxd 51 S11 E1 C1 PC 0 LR 1976FAAC0 ESR 82000005 FAR 10");
}

TEST_F(Tally, AFaultAddressHasItsPointerAuthenticationBitsOff)
{
    Crash("x", 1, Fault(11, 1, 0xbf0000019892eac4ull, 0xdeadff000000beefull, 0xffffffffffffffffull));
    const std::string last = PageOf(1).at(6);
    EXPECT_NE(last.find("PC 19892EAC4 LR 7F000000BEEF"), std::string::npos) << last;
    EXPECT_NE(last.find("FAR FFFFFFFFFFFFFFFF"), std::string::npos) << last;
}

TEST_F(Tally, TheLedgerPageBeforeAnyCrashSaysNone)
{
    const Page p = PageOf(1);
    EXPECT_EQ(p.at(0), "CRASH 0 EXIT 0 NAMES 0 P2/3");
    EXPECT_EQ(p.at(4), "FIRST NONE");
    EXPECT_EQ(p.at(5), "TOP NONE");
    EXPECT_EQ(p.at(6), "LAST NONE");
    EXPECT_EQ(p.at(1), "");
}

TEST_F(Tally, TheNamesAreOrderedByCrashesThenExits)
{
    xnu_tally_exit("quiet", 1, 0, 0, 1);
    xnu_tally_exit("busy", 2, 0, 0, 1);
    xnu_tally_exit("busy", 3, 0, 0, 1);
    Crash("crasher", 4, Fault(6, 0, 0x10));
    const std::string line = PageOf(1).at(1);
    EXPECT_LT(line.find("crasher"), line.find("busy"));
    EXPECT_LT(line.find("busy"), line.find("quiet"));
}

TEST_F(Tally, TheExitPageShowsEachWatchedProcessAndItsLastTwoEnds)
{
    xnu_tally_exit("backboardd", 26, 0, 1, 9000);
    xnu_tally_exit("backboardd", 31, 6, 0, 20000);
    const auto f = Fault(6, 0, 0x1976faac0ull, 0x19892eac4ull, 0, 0x56000080u);
    xnu_tally_crash("backboardd", 31, &f, 20000);
    const Page p = PageOf(2, 0, 27);
    EXPECT_EQ(p.at(0), "BACKBOARDD AND SPRINGBOARD EXITS P3/3");
    EXPECT_EQ(p.at(1), "BACKBOARDD NOT RUNNING EXITS 2 CRASHES 1");
    EXPECT_EQ(p.at(2), "NEWEST 20S backboardd 31 S6 E0 C1 PC 1976FAAC0 LR 19892EAC4 ESR 56000080 FAR 0");
    EXPECT_EQ(p.at(3), "BEFORE 9S backboardd 26 X1");
    EXPECT_EQ(p.at(4), "SPRINGBOARD PID 27 EXITS 0 CRASHES 0");
    EXPECT_EQ(p.at(5), "NEWEST NONE");
    EXPECT_EQ(p.at(6), "BEFORE NONE");
}

TEST_F(Tally, ARunningProcessThatNeverExitedIsShownRunningWithNoExits)
{
    EXPECT_EQ(PageOf(2, 26, 27).at(1), "BACKBOARDD PID 26 EXITS 0 CRASHES 0");
}

TEST_F(Tally, NoLineIsLongerThanTheColumnsAndEveryCharacterIsOneTheFontHas)
{
    for (unsigned i = 0; i < lim.names + 4; i++) {
        const std::string name = "com.apple.verylongprocessname" + std::to_string(i);
        Crash(name.c_str(), 2147483647, Fault(2147483647, 2147483647, ~0ull, ~0ull, ~0ull, 0xffffffffu), ~0ull);
    }
    Crash("backboardd", 2147483647, Fault(2147483647, 2147483647, ~0ull, ~0ull, ~0ull, 0xffffffffu), ~0ull);
    Crash("SpringBoard", 2147483647, Fault(2147483647, 2147483647, ~0ull, ~0ull, ~0ull, 0xffffffffu), ~0ull);
    for (unsigned page = 1; page <= 2; page++) {
        const Page p = PageOf(page, 2147483647, 2147483647);
        for (unsigned i = 0; i < XNU_TALLY_LINES; i++) {
            const std::string line = p.at(i);
            EXPECT_LE(line.size(), 100u) << page << ":" << i;
            for (const char c : line) {
                EXPECT_TRUE((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == ' ' ||
                            c == '.' || c == '/' || c == '-' || c == ':')
                    << "page " << page << " line " << i << ": '" << c << "'";
            }
        }
    }
}

// The hooks and the one file that holds the state, as text.
TEST(TallySource, TheExitIsCountedByStatusAndTheCrashHookPassesTheRegisters)
{
    const std::string status = switch_ios::test::SourceText("../switch/diag/status.c");
    EXPECT_NE(status.find("switch_tally_note_exit(name, pid, signal, code);"), std::string::npos);
    const std::string crash = switch_ios::test::SourceText("../switch/diag/crash.c");
    const auto note = crash.find("switch_tally_note_crash(name, pid, signal, exception, code, regs ? fault : NULL);");
    ASSERT_NE(note, std::string::npos);
    EXPECT_LT(crash.find("switch_status_crash(name);"), note);
    EXPECT_LT(note, crash.find("if (regs == NULL) {"));
    for (const char *field : {"regs->pc", "regs->lr", "regs->far", "regs->esr", "sr_slide"})
        EXPECT_NE(crash.find(field), std::string::npos) << field;
}

TEST(TallySource, TheLedgerIsDebugOnlyAndHoldsItsLockOnlyToCopy)
{
    const std::string tally = switch_ios::test::SourceText("../switch/diag/tally.c");
    EXPECT_NE(tally.find("#if DEVELOPMENT || DEBUG"), std::string::npos);
    EXPECT_NE(tally.find("static LCK_SPIN_DECLARE(tally_lock, &tally_grp);"), std::string::npos);
    std::size_t at = 0;
    unsigned locks = 0;
    while ((at = tally.find("lck_spin_lock(&tally_lock);", at)) != std::string::npos) {
        const std::size_t end = tally.find("lck_spin_unlock(&tally_lock);", at);
        ASSERT_NE(end, std::string::npos);
        const std::string held = tally.substr(at + 28, end - at - 28);
        EXPECT_EQ(held.find("printf"), std::string::npos);
        EXPECT_EQ(held.find("os_log"), std::string::npos);
        EXPECT_EQ(held.find("thread_"), std::string::npos);
        locks++;
        at = end;
    }
    EXPECT_EQ(locks, 3u);
    const std::string objects = switch_ios::test::SourceText("../switch/objects.bzl");
    EXPECT_NE(objects.find("(\"osfmk/kern/sched_prim.c\", \"diag/tally.c\", [])"), std::string::npos);
}

TEST(TallySource, TheStripRotatesThePagesAndLogsAllOfThem)
{
    const std::string status = switch_ios::test::SourceText("../switch/diag/status.c");
    EXPECT_NE(status.find("(looks / SWITCH_STATUS_PAGE_LOOKS) % SWITCH_STATUS_PAGES"), std::string::npos);
    EXPECT_NE(status.find("switch_tally_page(pages[page], page, &tally_view, watched_pid);"), std::string::npos);
    EXPECT_NE(status.find("for (unsigned int page = 0; page < SWITCH_STATUS_PAGES; page++) {"), std::string::npos);
    EXPECT_NE(status.find("#define STATUS_MARKS 0"), std::string::npos);
}
