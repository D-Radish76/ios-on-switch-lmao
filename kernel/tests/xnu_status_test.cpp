// kernel/switch/diag/status.h, the decisions of SwitchStatus: which processes the strip follows, the CPU between two
// looks, the seven lines of text, when the strip over the GUI retires; and status.c's gating and locking as text.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include "bazel/testing/source_text.h"
#include "xnu_status_harness.h"

namespace {
constexpr uint64_t kSec = 1000000000ull, kMs = 1000000ull;
constexpr unsigned kLauncd = 0, kBackboardd = 1, kSpringBoard = 2, kDatamigrator = 3, kMigration = 4, kLocationd = 5,
                   kLsd = 6;

struct Lines {
    char text[8][XNU_STATUS_TEXT];
    std::string at(unsigned i) const
    {
        return text[i];
    }
};

xnu_status_view View()
{
    xnu_status_view v{};
    v.uptime_ns = 42 * kSec;
    v.ticks = 0x2a0;
    v.fan = true;
    v.read_ever = true;
    v.soc_mc = 41250;
    v.max_mc = 43900;
    v.pwm = 255;
    v.read_age_ms = 1400;
    v.crashed = "";
    v.exited = "";
    v.others = "";
    v.event = "LAUNCHD EXEC";
    return v;
}

Lines Compose(const xnu_status_view &v)
{
    Lines l{};
    xnu_status_lines(&v, l.text);
    return l;
}

class Status : public testing::Test {
protected:
    void SetUp() override
    {
        xnu_status_reset();
        lim = xnu_status_limits_get();
    }
    xnu_status_limits lim{};
};
}  // namespace

TEST_F(Status, FollowsTheSevenProcessesTheUserListed)
{
    EXPECT_EQ(lim.procs, 7u);
    EXPECT_EQ(xnu_status_slot("launchd"), kLauncd);
    EXPECT_EQ(xnu_status_slot("backboardd"), kBackboardd);
    EXPECT_EQ(xnu_status_slot("SpringBoard"), kSpringBoard);
    EXPECT_EQ(xnu_status_slot("datamigrator"), kDatamigrator);
    EXPECT_EQ(xnu_status_slot("migrationpluginwrapper"), kMigration);
    EXPECT_EQ(xnu_status_slot("locationd"), kLocationd);
    EXPECT_EQ(xnu_status_slot("lsd"), kLsd);
}

TEST_F(Status, ANameCutToSixteenCharactersMatchesTheAliasItStartsWith)
{
    EXPECT_EQ(xnu_status_slot("com.apple.datami"), kDatamigrator);
    EXPECT_EQ(xnu_status_slot("com.apple.migrat"), kMigration);
    EXPECT_EQ(xnu_status_slot("com.apple.datamigrator"), kDatamigrator);
}

TEST_F(Status, OtherProcessesAndNearMissesAreNone)
{
    for (const char *name : {"", "kernel_task", "launchd2", "Launchd", "locationd2", "ls", "lsd2", "springboard",
                             "com.apple.foo", "com.apple.datamigrators", "notifyd"})
        EXPECT_EQ(xnu_status_slot(name), lim.procs) << name;
    // Sixteen characters is a cut name only when an alias starts with it.
    EXPECT_EQ(xnu_status_slot("com.apple.xxxxxxx"), lim.procs);
    EXPECT_EQ(xnu_status_slot("0123456789abcdef"), lim.procs);
}

TEST_F(Status, TheFirstLookHasNoCpuDeltaTheNextOneDoes)
{
    xnu_status_note(kLauncd, 1, 4, 1, 2, 500 * kMs);
    EXPECT_EQ(xnu_status_delta_ns(kLauncd), 0u);
    xnu_status_note(kLauncd, 1, 4, 0, 3, 530 * kMs);
    EXPECT_EQ(xnu_status_delta_ns(kLauncd), 30 * kMs);
    xnu_status_note(kLauncd, 1, 4, 0, 3, 530 * kMs);
    EXPECT_EQ(xnu_status_delta_ns(kLauncd), 0u);
}

TEST_F(Status, ARestartedProcessStartsAgain)
{
    xnu_status_note(kBackboardd, 61, 8, 1, 1, 900 * kMs);
    xnu_status_note(kBackboardd, 77, 3, 1, 0, 40 * kMs);
    EXPECT_EQ(xnu_status_delta_ns(kBackboardd), 0u);
    xnu_status_note(kBackboardd, 77, 3, 1, 0, 90 * kMs);
    EXPECT_EQ(xnu_status_delta_ns(kBackboardd), 50 * kMs);
}

TEST_F(Status, CpuTimeNeverRunsBackwards)
{
    xnu_status_note(kLsd, 90, 2, 0, 1, 700 * kMs);
    xnu_status_note(kLsd, 90, 2, 0, 1, 600 * kMs);
    EXPECT_EQ(xnu_status_delta_ns(kLsd), 0u);
}

TEST_F(Status, AProcessThatExitedLeavesNoDeltaBehind)
{
    xnu_status_note(kDatamigrator, 120, 2, 1, 1, 100 * kMs);
    xnu_status_note(kDatamigrator, 0, 0, 0, 0, 0);
    xnu_status_note(kDatamigrator, 120, 2, 1, 1, 300 * kMs);
    EXPECT_EQ(xnu_status_delta_ns(kDatamigrator), 0u);
}

TEST_F(Status, ALookIsDueOncePerPeriodAndTheFirstAtOnce)
{
    EXPECT_TRUE(xnu_status_due(5 * kSec, 0));
    EXPECT_FALSE(xnu_status_due(5 * kSec + lim.period_ns - 1, 5 * kSec));
    EXPECT_TRUE(xnu_status_due(5 * kSec + lim.period_ns, 5 * kSec));
}

TEST_F(Status, TheStripOverTheGuiRetiresTwentySecondsAfterBootComplete)
{
    EXPECT_EQ(lim.after_boot_ns, 20 * kSec);
    EXPECT_TRUE(xnu_status_strip_on(30 * kSec, 0));
    EXPECT_TRUE(xnu_status_strip_on(100 * kSec, 100 * kSec));
    EXPECT_TRUE(xnu_status_strip_on(100 * kSec + 20 * kSec - 1, 100 * kSec));
    EXPECT_FALSE(xnu_status_strip_on(100 * kSec + 20 * kSec, 100 * kSec));
    EXPECT_FALSE(xnu_status_strip_on(900 * kSec, 100 * kSec));
    EXPECT_TRUE(xnu_status_strip_on(90 * kSec, 100 * kSec));
}

TEST_F(Status, TheSummaryHasUptimeTickTemperaturesPwmAndTheAgeOfTheReading)
{
    const Lines l = Compose(View());
    EXPECT_EQ(l.at(0), "UP 42S TICK 000002A0 SOC 41.2C MAX 43.9C PWM 255 READ 1S AGO BOOT NOT COMPLETE P1/3");
}

TEST_F(Status, AReadingOlderThanTheFanServicesWindowIsStale)
{
    xnu_status_view v = View();
    v.read_age_ms = lim.stale_ms;
    EXPECT_EQ(Compose(v).at(0).find("STALE"), std::string::npos);
    v.read_age_ms = lim.stale_ms + 1;
    EXPECT_NE(Compose(v).at(0).find("READ 3S AGO STALE"), std::string::npos);
}

TEST_F(Status, TheFanBeforeItsFirstReadingAndBeforeItStartedSayWhy)
{
    xnu_status_view v = View();
    v.read_ever = false;
    v.pwm = 255;
    EXPECT_NE(Compose(v).at(0).find("SOC NO READING PWM 255"), std::string::npos);
    v.fan = false;
    EXPECT_NE(Compose(v).at(0).find("FAN NOT STARTED"), std::string::npos);
    EXPECT_EQ(Compose(v).at(0).find("SOC"), std::string::npos);
}

TEST_F(Status, ABootThatCompletedSaysSo)
{
    xnu_status_view v = View();
    v.boot_complete = true;
    const std::string line = Compose(v).at(0);
    EXPECT_NE(line.find(" BOOT COMPLETE"), std::string::npos);
    EXPECT_EQ(line.find("NOT"), std::string::npos);
}

TEST_F(Status, TemperaturesRoundDownToATenthAndNeverShowANegativeNumber)
{
    xnu_status_view v = View();
    v.soc_mc = 99999;
    v.max_mc = 100;
    std::string line = Compose(v).at(0);
    EXPECT_NE(line.find("SOC 99.9C MAX 0.1C"), std::string::npos);
    v.soc_mc = -5000;
    v.max_mc = 0;
    line = Compose(v).at(0);
    EXPECT_NE(line.find("SOC 0.0C MAX 0.0C"), std::string::npos);
}

TEST_F(Status, AProcessCellHasPidThreadsRunningBlockedAndCpuMilliseconds)
{
    xnu_status_note(kSpringBoard, 71, 38, 2, 11, 1000 * kMs);
    xnu_status_note(kSpringBoard, 71, 38, 2, 11, 1250 * kMs);
    const Lines l = Compose(View());
    EXPECT_NE(l.at(1).find("SPRINGBOARD 71 T38 R2 W11 C250"), std::string::npos) << l.at(1) << "|" << l.at(2);
}

TEST_F(Status, AProcessThatIsNotRunningIsNamedNone)
{
    const Lines l = Compose(View());
    std::string all = l.at(1) + l.at(2) + l.at(3);
    for (unsigned slot = 0; slot < lim.procs; slot++)
        EXPECT_NE(all.find(std::string(xnu_status_label(slot)) + " NONE"), std::string::npos) << slot;
}

TEST_F(Status, EveryProcessIsOnTheStripAtRealisticNumbers)
{
    for (unsigned slot = 0; slot < lim.procs; slot++) {
        xnu_status_note(slot, static_cast<int>(100 + slot), 40 + slot, 3, 12, 1 * kSec);
        xnu_status_note(slot, static_cast<int>(100 + slot), 40 + slot, 3, 12, 1 * kSec + 4321 * kMs);
    }
    const Lines l = Compose(View());
    const std::string all = l.at(1) + "|" + l.at(2) + "|" + l.at(3);
    for (unsigned slot = 0; slot < lim.procs; slot++) {
        EXPECT_NE(all.find(std::string(xnu_status_label(slot)) + " " + std::to_string(100 + slot) + " T"),
                  std::string::npos)
            << xnu_status_label(slot) << " in " << all;
    }
    EXPECT_NE(all.find("C4321"), std::string::npos);
}

TEST_F(Status, NoLineIsLongerThanTheColumnsAndAnExtremeTableIsCutNotOverrun)
{
    for (unsigned slot = 0; slot < lim.procs; slot++) {
        xnu_status_note(slot, 99999, 999, 999, 999, 0);
        xnu_status_note(slot, 99999, 999, 999, 999, 99999 * kMs);
    }
    xnu_status_view v = View();
    v.uptime_ns = 999999 * kSec;
    v.ticks = 0xffffffffu;
    v.soc_mc = 2147483647;
    v.max_mc = 2147483647;
    v.pwm = 4294967295u;
    v.read_age_ms = 4000000000000ull;
    v.crashes = 4294967295u;
    v.crashed = "com.apple.longnam";
    v.exits = 4294967295u;
    v.exited = "com.apple.longnam";
    v.exited_pid = 2147483647;
    v.exited_signal = 2147483647;
    v.previous = true;
    v.previous_code = 0xffffffffu;
    v.previous_count = 4294967295u;
    v.display_known = true;
    v.frame_ends = ~0ull;
    v.swizzled = v.swaps = v.presents = v.direct = v.gpu = v.bytes = v.underflows = v.rejected = v.refused = 4294967295u;
    v.hw_rotate = v.rotated = v.double_buffered = v.direct_on = true;
    v.event = "A STEP NAME THAT IS FAR TOO LONG TO FIT ON ONE LINE OF THE STATUS STRIP AND KEEPS GOING FOR MANY MORE CHARACTERS THAN A LINE HAS";
    const Lines l = Compose(v);
    for (unsigned i = 0; i < lim.lines; i++)
        EXPECT_LE(l.at(i).size(), lim.columns) << i << ": " << l.at(i);
    EXPECT_NE(l.at(lim.lines - 1).find("CRASH"), std::string::npos);
    EXPECT_NE(l.at(4).find("DISP"), std::string::npos);
}

TEST_F(Status, TheSevenLinesAreTheSummaryThreeOfProcessesTheDisplayTheOthersAndTheEvents)
{
    EXPECT_EQ(lim.lines, 7u);
    const Lines l = Compose(View());
    EXPECT_EQ(l.at(0).rfind("UP 42S", 0), 0u);
    EXPECT_NE(l.at(1).find("LAUNCHD NONE"), std::string::npos);
    EXPECT_EQ(l.at(4).rfind("DISP ", 0), 0u);
    EXPECT_EQ(l.at(5), "");
    EXPECT_EQ(l.at(6).rfind("CRASH 0 EXIT 0", 0), 0u);
}

TEST_F(Status, TheEventLineHasCrashesExitsTheLastExitAndTheLastStep)
{
    EXPECT_EQ(Compose(View()).at(6), "CRASH 0 EXIT 0 EVENT LAUNCHD EXEC");
    xnu_status_view v = View();
    v.crashes = 2;
    v.crashed = "SpringBoard";
    v.exits = 3;
    v.exited = "backboardd";
    v.exited_pid = 26;
    v.exited_code = 1;
    v.event = "ORIGINAL PID1 EL0 SYSCALL OBSERVED";
    EXPECT_EQ(Compose(v).at(6),
              "CRASH 2 LAST SpringBoard EXIT 3 LAST backboardd 26 X1 EVENT ORIGINAL PID1 EL0 SYSCALL OBSERVED");
}

TEST_F(Status, AnExitBySignalShowsTheSignalNotTheCode)
{
    xnu_status_view v = View();
    v.exits = 1;
    v.exited = "backboardd";
    v.exited_pid = 26;
    v.exited_signal = 6;
    v.exited_code = 0;
    EXPECT_NE(Compose(v).at(6).find("EXIT 1 LAST backboardd 26 S6 EVENT"), std::string::npos);
}

TEST_F(Status, TheLastBootsDurableMarkIsOnTheEventLineOnlyWhenOneWasRead)
{
    xnu_status_view v = View();
    EXPECT_EQ(Compose(v).at(6).find("PREV"), std::string::npos);
    v.previous = true;
    v.previous_code = 0x73;
    v.previous_count = 12;
    EXPECT_EQ(Compose(v).at(6), "CRASH 0 EXIT 0 PREV 00000073 N12 EVENT LAUNCHD EXEC");
}

TEST_F(Status, TheDisplayLineSaysWhoScansTheScreenAndWhatTheDriverCounted)
{
    xnu_status_view v = View();
    EXPECT_EQ(Compose(v).at(4), "DISP LOADER FB OVL 0 NO DRIVER REPORT");
    v.display_known = true;
    v.frame_ends = 5;
    EXPECT_EQ(Compose(v).at(4), "DISP LOADER FB OVL 0 SWZ 0 SW 0 PR 0 DI 0 GC 0 BY 0 UF 0 RJ 0 RF 0 FE 5");
    v.display_owned = true;
    v.frames = 311;
    v.swizzled = 400;
    v.swaps = 9;
    v.presents = 8;
    v.direct = 1;
    v.gpu = 2;
    v.bytes = 3;
    v.underflows = 4;
    v.rejected = 6;
    v.refused = 7;
    v.hw_rotate = v.rotated = v.double_buffered = v.direct_on = true;
    EXPECT_EQ(Compose(v).at(4),
              "DISP DRIVER OVL 311 SWZ 400 SW 9 PR 8 DI 1 GC 2 BY 3 UF 4 RJ 6 RF 7 FE 5 HW ROT DBL DIR");
}

TEST_F(Status, TheOtherLineNamesTheProcessesTheTableDoesNotFollow)
{
    xnu_status_other_reset();
    EXPECT_TRUE(xnu_status_other_add(12, "configd"));
    EXPECT_TRUE(xnu_status_other_add(30, "com.apple.longnamed.daemon"));
    EXPECT_STREQ(xnu_status_other_text(), "OTHER 12 configd 30 com.apple.lo");
    xnu_status_view v = View();
    v.others = xnu_status_other_text();
    EXPECT_EQ(Compose(v).at(5), "OTHER 12 configd 30 com.apple.lo");
}

TEST_F(Status, TheOtherLineDropsWhatDoesNotFitInTheColumns)
{
    xnu_status_other_reset();
    unsigned added = 0;
    for (int pid = 100; pid < 140; pid++)
        added += xnu_status_other_add(pid, "notifyd") ? 1 : 0;
    EXPECT_GT(added, 0u);
    EXPECT_LT(added, 40u);
    EXPECT_LE(strlen(xnu_status_other_text()), lim.columns);
    EXPECT_FALSE(xnu_status_other_add(140, "notifyd"));
}

TEST_F(Status, EveryCharacterItWritesIsOneTheDiagnosticFontHas)
{
    for (unsigned slot = 0; slot < lim.procs; slot++) {
        xnu_status_note(slot, 12, 5, 1, 2, 0);
        xnu_status_note(slot, 12, 5, 1, 2, 7 * kMs);
    }
    xnu_status_view v = View();
    v.boot_complete = true;
    const Lines l = Compose(v);
    for (unsigned i = 0; i < lim.lines; i++) {
        for (char c : l.at(i))
            EXPECT_EQ(std::string("+,%").find(c), std::string::npos) << c << " in " << l.at(i);
    }
}

TEST(StatusSource, TheCollectorIsDebugOnlyAndFollowsSwitchProcsLockOrder)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/status.c");
    const size_t guard = source.find("#if DEVELOPMENT || DEBUG");
    ASSERT_NE(guard, std::string::npos);
    EXPECT_LT(guard, source.find("void switch_status_exec(void)"));
    EXPECT_LT(guard, source.find("void switch_status_look("));
    EXPECT_EQ(source.rfind("#endif"), source.find("#endif /* DEVELOPMENT || DEBUG */"));
    // The thread call is the only place that walks tasks and locks threads; the tick only decides and enters it.
    const std::string tick = switch_ios::test::Body(source, "void switch_status_tick(uint64_t now)");
    for (const char *taken : {"tasks_threads_lock", "task_lock", "thread_lock", "splsched", "os_log"})
        EXPECT_EQ(tick.find(taken), std::string::npos) << taken;
    EXPECT_NE(tick.find("thread_call_enter"), std::string::npos);
    // Every reference it takes it drops.
    auto count = [&](const char *needle) {
        size_t n = 0;
        for (size_t at = source.find(needle); at != std::string::npos; at = source.find(needle, at + 1))
            n++;
        return n;
    };
    EXPECT_EQ(count("task_reference("), count("task_deallocate("));
    EXPECT_EQ(count("thread_reference("), count("thread_deallocate("));
    // The task list lock is released before any task or thread lock is taken.
    const size_t find = source.find("status_find(task_t");
    const size_t unlock = source.find("lck_mtx_unlock(&tasks_threads_lock)", find);
    EXPECT_LT(unlock, source.find("task_lock(task)"));
}

TEST(StatusSource, OnlyTheTickTheExecTheCrashLogAndTheExitReachIt)
{
    const std::string stall = switch_ios::test::SourceText("../switch/diag/stall.c");
    EXPECT_NE(stall.find("switch_status_exec();"), std::string::npos);
    EXPECT_NE(stall.find("switch_status_tick(now);"), std::string::npos);
    const std::string crash = switch_ios::test::SourceText("../switch/diag/crash.c");
    EXPECT_NE(crash.find("switch_status_crash(name);"), std::string::npos);
    const std::string exit = switch_ios::test::SourceText("../switch/diag/exit.c");
    EXPECT_NE(exit.find("switch_status_exit(proc_best_name(p), proc_getpid(p), WTERMSIG(rv), WEXITSTATUS(rv));"),
              std::string::npos);
    // The exit hook runs before the crash-only filter: every exit is counted, not only the ones SwitchCrash reports.
    EXPECT_LT(exit.find("switch_status_exit("), exit.find("flags & "));
    const std::string objects = switch_ios::test::SourceText("../switch/objects.bzl");
    EXPECT_NE(objects.find("(\"osfmk/kern/sched_prim.c\", \"diag/status.c\", [])"), std::string::npos);
}

TEST(StatusSource, TheOverlayStaysOffTheGuiWhenAskedAndAfterBoot)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/status.c");
    EXPECT_NE(source.find("PE_parse_boot_argn(\"switch-no-diag-overlay\""), std::string::npos);
    EXPECT_NE(source.find("switch_boot_panel_enable(switch_status_strip_on(now_ns, boot_ns))"), std::string::npos);
    EXPECT_NE(source.find("if (!status_overlay_off)"), std::string::npos);
}

TEST(StatusSource, ThePanelAndTheBandAreDebugOnlyAndTheStripKeepsClearOfTheLines)
{
    const std::string trace = switch_ios::test::SourceText("../../diagnostics/switch/SwitchBootTrace.c");
    EXPECT_NE(trace.find("#define PANEL_Y        592u"), std::string::npos);
    EXPECT_NE(trace.find("#define PANEL_PITCH    16u"), std::string::npos);
    EXPECT_NE(trace.find("#define PANEL_FIRST    592u"), std::string::npos);
    EXPECT_NE(trace.find("#define PANEL_COLUMNS  112u"), std::string::npos);
    EXPECT_EQ(112u % 16u, 0u);
    EXPECT_EQ(592u % 16u, 0u);
    EXPECT_LE(592u + 112u, 720u);
    // The diagnostic text stops at logical y 704; the strip's seven lines end below the last text row.
    EXPECT_LE(592u + 16u * 6u + 14u, 704u);
}

TEST(StatusSource, TheDurableStageMarksStayOffUntilTheOwnerApprovesThem)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/status.c");
    EXPECT_NE(source.find("#define STATUS_MARKS 0"), std::string::npos);
    EXPECT_NE(source.find("if (STATUS_MARKS && boot_ns == 0)"), std::string::npos);
    EXPECT_NE(source.find("switch_power_trail_mark(SWITCH_MARK_USER | stage)"), std::string::npos);
}

TEST(StatusSource, TheDisplayLineReadsTheDriversMembersAndNoRegister)
{
    const std::string display = switch_ios::test::SourceText("../../drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp");
    const std::string snapshot =
        switch_ios::test::Between(display, "void statusSnapshot(switch_boot_display *out) const", "\n    }\n");
    for (const char *forbidden : {"readl", "writel", "mmio", "Mmio", "write32", "read32", "reg"})
        EXPECT_EQ(snapshot.find(forbidden), std::string::npos) << forbidden;
    EXPECT_NE(display.find("extern \"C\" bool switch_display_status(switch_boot_display *out)"), std::string::npos);
}
