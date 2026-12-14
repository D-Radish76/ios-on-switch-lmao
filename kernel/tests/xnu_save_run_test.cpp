// kernel/switch/diag/save.c itself, run on the host: the look publishes, the writer composes and writes, and the test
// reads the file back as the Mac does. xnu_save_test.cpp tests the pieces; this is what joins them, which a
// piece cannot show. Run 7's records carried no PROC, SD or FEWHY line because the writer's view never named the
// published copies; a test of the composing function alone passed.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "xnu_save_harness.h"
#include "xnu_save_run.h"

namespace {
constexpr uint64_t kFirstLookMs = 2300;
constexpr uint64_t kLookMs = 2000;
constexpr unsigned kLooksPerRecord = 15;
constexpr unsigned kRingStart = 4;

struct Record {
    bool present = false;
    xnu_save_header_view header{};
    std::string body;
};

Record ReadSlot(unsigned file, unsigned slot)
{
    Record r;
    const uint8_t *bytes = xnu_run_slot(file, slot);

    if (bytes == nullptr || xnu_save_check(bytes) != 1)
        return r;
    r.present = true;
    r.header = xnu_save_header_get(bytes);
    r.body.assign(reinterpret_cast<const char *>(bytes) + xnu_save_header_bytes(), r.header.body_bytes);
    return r;
}

bool Has(const Record &r, const char *text)
{
    return r.body.find(text) != std::string::npos;
}

xnu_run_machine Machine(unsigned n)
{
    xnu_run_machine m{};
    m.sd_known = true;
    m.sd_requests = 100u * (n + 1);
    m.sd_mib = 10u * (n + 1);
    m.sd_busy_ms = 500u * (n + 1);
    m.sd_wall_ms = 2000u * (n + 1);
    m.sd_max_latency_us = 25000;
    m.display_known = true;
    m.frame_end_why = 3;
    return m;
}

// One boot: 7 periodic records at 30 s from the first look, with SwitchProc's rounds in between.
struct Boot {
    bool enabled = false;
    int qos = 0;
    unsigned file = 0;
    std::vector<Record> ring;
    bool balanced = false;
    unsigned fsyncs = 0, writer_runs = 0;

    Boot()
    {
        xnu_run_reset();
        enabled = xnu_run_start();
        qos = xnu_run_qos();
        xnu_run_proc("lsd", 100, 40, false, 0, 0);
        xnu_run_proc("SpringBoard", 27, 900, false, 0, 0);
        for (unsigned n = 0; n <= 6 * kLooksPerRecord; n++) {
            if (n % kLooksPerRecord == kLooksPerRecord - 1) {
                xnu_run_proc("lsd", 100, 40 + 10u * n, true, 150, 2000);
                xnu_run_proc("SpringBoard", 27, 900 + n, true, 4, 2000);
            }
            const xnu_run_machine m = Machine(n);
            xnu_run_look(kFirstLookMs + kLookMs * n, n, n % kLooksPerRecord == 0, &m, "UP 93S TICK 000002DC");
        }
        file = xnu_run_file_index();
        for (unsigned slot = kRingStart; slot < kRingStart + 8; slot++)
            ring.push_back(ReadSlot(file, slot));
        balanced = xnu_run_spin_balanced();
        fsyncs = xnu_run_fsyncs();
        writer_runs = xnu_run_writer_runs();
    }
};

const Boot &RunSaveHarness()
{
    static const Boot boot;
    return boot;
}

TEST(SaveRun, TheWriterIsEnabledAtTheQosRun7Chose)
{
    EXPECT_TRUE(RunSaveHarness().enabled);
    EXPECT_EQ(RunSaveHarness().qos, 5);
}

TEST(SaveRun, SevenPeriodicRecordsFollowEachOtherAndNothingStopsAfterTheFourth)
{
    const Boot &boot = RunSaveHarness();

    for (unsigned i = 0; i < 7; i++) {
        ASSERT_TRUE(boot.ring[i].present);
        EXPECT_EQ(boot.ring[i].header.looks, i * kLooksPerRecord);
        EXPECT_EQ(boot.ring[i].header.slot, kRingStart + i);
    }
    EXPECT_FALSE(boot.ring[7].present);
    EXPECT_EQ(boot.ring[6].header.requests, 7u);
    EXPECT_EQ(boot.ring[6].header.ok, 6u);
    EXPECT_EQ(boot.ring[6].header.failed, 0u);
}

TEST(SaveRun, EveryRecordCarriesTheLoadLines)
{
    for (unsigned i = 0; i < 7; i++) {
        ASSERT_TRUE(RunSaveHarness().ring[i].present);
        EXPECT_TRUE(Has(RunSaveHarness().ring[i], "LOAD\n")) << i;
        EXPECT_TRUE(Has(RunSaveHarness().ring[i], "SD RQ ")) << i;
        EXPECT_TRUE(Has(RunSaveHarness().ring[i], "FEWHY 3\n")) << i;
    }
}

TEST(SaveRun, TheLoadLinesFollowThePagesAndComeBeforeTheNames)
{
    const Record &r = RunSaveHarness().ring[3];
    const size_t page3 = r.body.find("PAGE 3\n"), load = r.body.find("LOAD\n"), names = r.body.find("NAMES\n");

    ASSERT_TRUE(page3 != std::string::npos && load != std::string::npos && names != std::string::npos);
    EXPECT_LT(page3, load);
    EXPECT_LT(load, names);
}

TEST(SaveRun, TheProcessLinesAreSwitchProcsLatestRound)
{
    const Record &first = RunSaveHarness().ring[0], &last = RunSaveHarness().ring[6];

    EXPECT_TRUE(Has(first, "PROC lsd 100 CPU 40 FIRST MS\n"));
    EXPECT_TRUE(Has(last, "PROC lsd 100 CPU 930 MS +150 IN 2000 MS\n"));
    EXPECT_TRUE(Has(last, "PROC SpringBoard 27 CPU 989 MS +4 IN 2000 MS\n"));
}

TEST(SaveRun, TheCardCountersAreTheLooksCopy)
{
    EXPECT_TRUE(Has(RunSaveHarness().ring[0], "SD RQ 100 MIB 10 BUSY 500 OF 2000 MS MAXLAT 25000 US ERR 0\n"));
    EXPECT_TRUE(Has(RunSaveHarness().ring[6], "SD RQ 9100 MIB 910 BUSY 45500 OF 182000 MS MAXLAT 25000 US ERR 0\n"));
}

TEST(SaveRun, EveryRecordCarriesItsPhaseWordsAfterTheFirst)
{
    EXPECT_EQ(RunSaveHarness().ring[0].header.version, 2u);
    EXPECT_GT(RunSaveHarness().ring[2].header.io_cpu_us, 0u);
    EXPECT_GT(RunSaveHarness().ring[2].header.io_runq_us, 0u);
}

TEST(SaveRun, NoLockIsLeftHeldAndEveryRequestWasSynced)
{
    EXPECT_TRUE(RunSaveHarness().balanced);
    EXPECT_EQ(RunSaveHarness().fsyncs, RunSaveHarness().writer_runs);
}

// The same boot after its seventh record: the card and display unknown, a writer that does not run, a failed fsync.
struct After {
    Record unknown, held_slot, coalesced, failed_slot, retried;
    unsigned runs_before_hold = 0, runs_while_held = 0, runs_after_release = 0;

    After()
    {
        const Boot &boot = RunSaveHarness();
        const unsigned file = boot.file;
        const uint64_t base = kFirstLookMs + kLookMs * 7 * kLooksPerRecord;
        const xnu_run_machine none{};

        xnu_run_look(base, 105, true, &none, "UP 213S");
        unknown = ReadSlot(file, kRingStart + 7);
        runs_before_hold = xnu_run_writer_runs();
        xnu_run_hold(true);
        xnu_run_look(base + 30000, 120, true, &none, "UP 243S");
        xnu_run_look(base + 60000, 135, true, &none, "UP 273S");
        runs_while_held = xnu_run_writer_runs();
        held_slot = ReadSlot(file, kRingStart + 8);
        xnu_run_release();
        runs_after_release = xnu_run_writer_runs();
        coalesced = ReadSlot(file, kRingStart + 8);
        xnu_run_fsync_result(5);
        xnu_run_look(base + 90000, 150, true, &none, "UP 303S");
        failed_slot = ReadSlot(file, kRingStart + 9);
        xnu_run_fsync_result(0);
        xnu_run_look(base + 92000, 151, false, &none, "UP 305S");
        xnu_run_look(base + 100100, 156, false, &none, "UP 313S");
        retried = ReadSlot(file, kRingStart + 10);
    }
};

const After &Later()
{
    static const After after;
    return after;
}

TEST(SaveRun, ACardAndADisplayThatAreNotThereSayNoneAndNothingIsLeftOut)
{
    ASSERT_TRUE(Later().unknown.present);
    EXPECT_TRUE(Has(Later().unknown, "SD NONE\n"));
    EXPECT_TRUE(Has(Later().unknown, "FEWHY NONE\n"));
    EXPECT_TRUE(Has(Later().unknown, "PROC lsd 100 CPU 930"));
}

TEST(SaveRun, AWriterThatDoesNotRunWritesNothingAndTheNextRunCatchesUpWithOneRecord)
{
    EXPECT_EQ(Later().runs_while_held, Later().runs_before_hold);
    EXPECT_FALSE(Later().held_slot.present);
    EXPECT_EQ(Later().runs_after_release, Later().runs_before_hold + 1);
    ASSERT_TRUE(Later().coalesced.present);
    EXPECT_EQ(Later().coalesced.header.looks, 135u);
}

TEST(SaveRun, AFailedFsyncIsRetriedAfterTheWaitAndNotBefore)
{
    ASSERT_TRUE(Later().failed_slot.present);
    EXPECT_EQ(Later().failed_slot.header.failed, 0u);
    ASSERT_TRUE(Later().retried.present);
    EXPECT_EQ(Later().retried.header.looks, 156u);
    EXPECT_EQ(Later().retried.header.failed, 1u);
    EXPECT_EQ(Later().retried.header.last_errno, 5);
    EXPECT_EQ(Later().retried.header.last_fsync, 5);
    EXPECT_EQ(Later().retried.header.consecutive_fails, 1u);
}
}  // namespace
