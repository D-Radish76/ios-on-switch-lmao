// The T2-L screen lines: what a run shows, what is marked bad, and that no line outgrows the screen.
#include <gtest/gtest.h>

#include <string>

extern "C" {
#include "../t2l_report.h"
}

namespace {
switch_t2l_result good()
{
    switch_t2l_result r{};
    r.limits = {{60000, 10000}, 15000, 3};
    r.passes = r.taken = 4;
    r.first_millicelsius = 30000;
    r.last_millicelsius = 40000;
    r.highest_millicelsius = 40000;
    r.highest_duty = 76;
    r.prelude_ran = 1;
    r.planned_passes = 4;
    r.period_us = 1000000;
    r.max_runtime_us = 20000000;
    r.elapsed_us = 3200000;
    r.longest_pass_us = 61000;
    return r;
}

std::string line(const switch_t2l_line *lines, unsigned i)
{
    return std::string(lines[i].text.text, lines[i].text.length);
}
}  // namespace

TEST(T2lReport, ARunShowsItsLimitsItsReadingsAndTheDutyAsNotWritten)
{
    switch_t2l_line lines[SWITCH_T2L_LINES];
    const auto r = good();
    switch_t2l_lines(&r, lines);
    EXPECT_NE(line(lines, 2).find("STOP AT 60.000 C"), std::string::npos);
    EXPECT_NE(line(lines, 2).find("MAX DROP 15.000 C"), std::string::npos);
    EXPECT_NE(line(lines, 3).find("PLAN PASSES 4. PERIOD US 1000000. TIME CAP US 20000000"), std::string::npos);
    EXPECT_NE(line(lines, 4).find("PASSES 4. READINGS TAKEN 4. REFUSED OR FAILED 0"), std::string::npos);
    EXPECT_NE(line(lines, 5).find("FIRST 30.000 C. LAST 40.000 C. HIGHEST 40.000 C"), std::string::npos);
    EXPECT_NE(line(lines, 6).find("76 OF 102. SHOWN, NOT WRITTEN"), std::string::npos);
    EXPECT_NE(line(lines, 7).find("ELAPSED US 3200000. LONGEST PASS US 61000"), std::string::npos);
    EXPECT_NE(line(lines, 9).find("T2L COMPLETE CODE 0000"), std::string::npos);
    for (unsigned i = 0; i < SWITCH_T2L_LINES; ++i)
        EXPECT_FALSE(lines[i].bad) << i;
}

TEST(T2lReport, AStopAndRefusedPassesAreRedAndNoTemperatureIsShownWithoutAReading)
{
    switch_t2l_line lines[SWITCH_T2L_LINES];
    switch_t2l_result r{};
    r.limits = {{60000, 10000}, 15000, 3};
    r.passes = 3;
    r.refused_or_failed = 3;
    r.stop = T2L_STOP_REQUESTED;
    switch_t2l_lines(&r, lines);
    EXPECT_TRUE(lines[4].bad);
    EXPECT_TRUE(lines[9].bad);
    EXPECT_EQ(lines[5].text.length, 0u);
    EXPECT_EQ(lines[6].text.length, 0u);
    EXPECT_NE(line(lines, 9).find("T2L STOPPED CODE 0C01"), std::string::npos);
    EXPECT_NE(line(lines, 9).find("STOP PATH"), std::string::npos);
}

TEST(T2lReport, NoLineIsLongerThanTheScreenAndTheWorstCaseStillFits)
{
    switch_t2l_line lines[SWITCH_T2L_LINES];
    switch_t2l_result r = good();
    r.limits = {{127000, 4294967295u}, 127000, 4294967295u};
    r.passes = r.taken = r.refused_or_failed = r.planned_passes = 4294967295u;
    r.period_us = r.max_runtime_us = 4294967295u;
    r.elapsed_us = r.longest_pass_us = 18446744073709551615ull;
    r.stop = T2L_STOP_NO_READING;
    switch_t2l_lines(&r, lines);
    for (unsigned i = 0; i < SWITCH_T2L_LINES; ++i)
        EXPECT_LE(lines[i].text.length, SWITCH_DIAG_LINE_MAX) << i;
}

TEST(T2lReport, AStopMilliCelsiusBelowZeroPrintsItsSign)
{
    switch_t2l_line lines[SWITCH_T2L_LINES];
    switch_t2l_result r = good();
    r.first_millicelsius = -1500;
    switch_t2l_lines(&r, lines);
    EXPECT_NE(line(lines, 5).find("FIRST -1.500 C"), std::string::npos);
}

TEST(T2lReport, TheTimeCapStopIsNamedAndRed)
{
    switch_t2l_line lines[SWITCH_T2L_LINES];
    switch_t2l_result r = good();
    r.stop = T2L_STOP_TIME_CAP;
    switch_t2l_lines(&r, lines);
    EXPECT_TRUE(lines[9].bad);
    EXPECT_NE(line(lines, 9).find("T2L STOPPED CODE 0C03. THE TIME CAP CAME BEFORE THE LAST PASS"), std::string::npos);
}
