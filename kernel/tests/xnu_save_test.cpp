// kernel/switch/diag/save.h, the decisions of SwitchSave: the 8 KiB record a status file holds, which slot a write takes, the
// pinned early records, the event limits, what failed I/O does to the writes after it; and save.c, the hooks and the
// kern_exec.c call as text (the three gates, no panic, no I/O in a hook or under a lock).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "bazel/testing/source_text.h"
#include "xnu_save_harness.h"

namespace {
using Slot = std::vector<uint8_t>;

const xnu_save_consts C = xnu_save_consts_get();

Slot Build(unsigned reason, unsigned slot, const char *body = "PAGE 1\n", const char *boot = "5B5F2A87-0000",
           unsigned boot_no = 1, uint64_t uptime = 1000)
{
    Slot s(C.slot_bytes);
    xnu_save_build(s.data(), reason, slot, boot_no, uptime, uptime - 10, 0, boot, "D6F7251D-0000", body);
    return s;
}

// A file as the Mac reader sees it: every slot's verdict.
struct Scan {
    unsigned valid = 0, empty = 0, bad = 0;
    std::vector<unsigned> seqs;
};

Scan ScanFile(const std::vector<Slot> &file)
{
    Scan scan;
    for (const Slot &slot : file) {
        switch (xnu_save_check(slot.data())) {
        case 0:
            scan.empty++;
            break;
        case 1:
            scan.valid++;
            scan.seqs.push_back(xnu_save_header_get(slot.data()).seq);
            break;
        default:
            scan.bad++;
        }
    }
    return scan;
}

// One request the way the writer makes it: take, plan, then the I/O's outcome.
struct Outcome {
    unsigned reasons = 0;
    xnu_save_plan plan{};
};

Outcome Request(uint64_t now, unsigned asked, int error = 0, int stage = 0, int fsync_rc = 0, bool short_write = false,
                unsigned written_override = ~0u)
{
    Outcome o;
    o.reasons = xnu_save_take(now, asked);
    if (o.reasons == 0)
        return o;
    o.plan = xnu_save_plan_for(o.reasons);
    const unsigned written = written_override != ~0u ? written_override : (error != 0 && fsync_rc == 0 ? 0 : o.plan.n);
    xnu_save_result(now, o.reasons, &o.plan, written, error, stage, fsync_rc, short_write, 3);
    return o;
}

class SaveTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        xnu_save_reset();
        xnu_save_mount(true);
    }
};
} // namespace

TEST(SaveLayout, ASlotIs8KiBAndAFileIsOneMiBOf128)
{
    EXPECT_EQ(C.slot_bytes, 8192u);
    EXPECT_EQ(C.slots, 128u);
    EXPECT_EQ(C.slot_bytes * C.slots, 1024u * 1024u);
    EXPECT_EQ(C.header_bytes + C.body_bytes, C.slot_bytes);
    EXPECT_EQ(xnu_save_header_bytes(), 256u);
    EXPECT_EQ(C.pins, 4u);
}

TEST(SaveLayout, TheCrcIsZlibs)
{
    EXPECT_EQ(xnu_save_crc("123456789", 9), 0xcbf43926u);
    EXPECT_EQ(xnu_save_crc("", 0), 0u);
}

TEST_F(SaveTest, ARecordCarriesWhatTheMacNeedsToPlaceItInARun)
{
    const Slot s = Build(C.periodic, 9, "PAGE 1\nLAUNCHD\n", "5B5F2A87-EE05", 7, 31000);
    ASSERT_EQ(xnu_save_check(s.data()), 1);
    const xnu_save_header_view h = xnu_save_header_get(s.data());
    EXPECT_EQ(h.seq, 1u);
    EXPECT_EQ(h.slot, 9u);
    EXPECT_EQ(h.boot_no, 7u);
    EXPECT_EQ(h.reason, C.periodic);
    EXPECT_EQ(h.uptime_ms, 31000u);
    EXPECT_STREQ(h.boot_uuid, "5B5F2A87-EE05");
    EXPECT_STREQ(h.kernel_uuid, "D6F7251D-0000");
    EXPECT_EQ(h.body_bytes, std::strlen("PAGE 1\nLAUNCHD\n"));
    EXPECT_EQ(std::memcmp(s.data(), "SWSTAT01", 8), 0);
    EXPECT_EQ(std::memcmp(s.data() + C.header_bytes, "PAGE 1\nLAUNCHD\n", h.body_bytes), 0);
}

TEST_F(SaveTest, EachRecordNumbersItselfAfterTheOneBefore)
{
    EXPECT_EQ(xnu_save_header_get(Build(C.first, 0).data()).seq, 1u);
    EXPECT_EQ(xnu_save_header_get(Build(C.periodic, 4).data()).seq, 2u);
    EXPECT_EQ(xnu_save_header_get(Build(C.periodic, 5).data()).seq, 3u);
}

TEST_F(SaveTest, AZeroedSlotIsEmptyAndNotACorruption)
{
    EXPECT_EQ(xnu_save_check(Slot(C.slot_bytes).data()), 0);
}

TEST_F(SaveTest, AFlippedBitInTheBodyOrTheHeaderFailsTheCrc)
{
    const Slot good = Build(C.periodic, 4, "PAGE 1\nA\n");
    Slot body = good;
    body[C.header_bytes + 2] ^= 0x01;
    EXPECT_EQ(xnu_save_check(body.data()), 4);
    Slot uptime = good;
    uptime[40] ^= 0x10;
    EXPECT_EQ(xnu_save_check(uptime.data()), 4);
    Slot crc = good;
    crc[64] ^= 0x01;
    EXPECT_EQ(xnu_save_check(crc.data()), 4);
}

TEST_F(SaveTest, AWriteCutShortFailsTheCrcWhetherTheSlotHeldNothingOrAnOlderRecord)
{
    const Slot good = Build(C.crash, 6, "PAGE 1\nCRASH 3\nPAGE 2\nTOP\n");
    const size_t content = C.header_bytes + std::strlen("PAGE 1\nCRASH 3\nPAGE 2\nTOP\n");
    for (const size_t kept : {size_t(1), size_t(8), size_t(255), size_t(256), size_t(270), content - 1}) {
        Slot cut = good;
        std::fill(cut.begin() + static_cast<long>(kept), cut.end(), 0);
        EXPECT_NE(xnu_save_check(cut.data()), 1) << "kept " << kept;
    }
    // A cut after the last byte of content changes nothing: the rest of a slot is padding, and the record is whole.
    Slot padding = good;
    std::fill(padding.begin() + static_cast<long>(content), padding.end(), 0);
    EXPECT_EQ(xnu_save_check(padding.data()), 1);

    const std::string older(3000, 'o');
    const Slot old = Build(C.periodic, 6, (older + "\n").c_str());
    for (const size_t kept : {size_t(256), size_t(300), size_t(1000), size_t(3200)}) {
        Slot mixed = old;
        std::copy(good.begin(), good.begin() + static_cast<long>(kept), mixed.begin());
        EXPECT_EQ(xnu_save_check(mixed.data()), 4) << "new prefix of " << kept << " over the old record";
    }
    // A cut so early it changed nothing leaves the old record whole; one that reached the end of the new content is the new one.
    Slot nothing = old;
    nothing[0] = good[0];
    EXPECT_EQ(xnu_save_header_get(nothing.data()).seq, xnu_save_header_get(old.data()).seq);
    EXPECT_EQ(xnu_save_check(nothing.data()), 1);
    Slot done = old;
    std::copy(good.begin(), good.begin() + static_cast<long>(content), done.begin());
    std::fill(done.begin() + static_cast<long>(content), done.end(), 0);
    EXPECT_EQ(xnu_save_header_get(done.data()).seq, xnu_save_header_get(good.data()).seq);
    EXPECT_EQ(xnu_save_check(done.data()), 1);
}

TEST_F(SaveTest, ASlotThatIsNotARecordIsToldApartFromOneThatIsHurt)
{
    Slot junk(C.slot_bytes, 0xa5);
    EXPECT_EQ(xnu_save_check(junk.data()), 2);
    Slot length = Build(C.periodic, 4);
    length[24] = 0xff;
    length[25] = 0xff;
    EXPECT_EQ(xnu_save_check(length.data()), 3);
}

TEST_F(SaveTest, OneHurtSlotLeavesTheRecordsBeforeAndAfterItReadable)
{
    std::vector<Slot> file(C.slots, Slot(C.slot_bytes));
    for (unsigned i = 0; i < 6; i++)
        file[i] = Build(i < 4 ? (1u << i) : C.periodic, i);
    file[3][C.header_bytes] ^= 0xff;
    file[5].assign(C.slot_bytes, 0);
    std::fill(file[4].begin() + 260, file[4].end(), 0);
    const Scan scan = ScanFile(file);
    EXPECT_EQ(scan.valid, 3u);
    EXPECT_EQ(scan.bad, 2u);
    EXPECT_EQ(scan.empty, C.slots - 5);
    EXPECT_EQ(scan.seqs, (std::vector<unsigned>{1, 2, 3}));
}

TEST_F(SaveTest, TheFilePickedForABootIsTheOlderOneAndTheBootNumberCountsUp)
{
    unsigned file = 9, boot_no = 0;
    xnu_save_pick_file(0, 0, &file, &boot_no);
    EXPECT_EQ(file, 0u);
    EXPECT_EQ(boot_no, 1u);
    xnu_save_pick_file(1, 0, &file, &boot_no);
    EXPECT_EQ(file, 1u);
    EXPECT_EQ(boot_no, 2u);
    xnu_save_pick_file(1, 2, &file, &boot_no);
    EXPECT_EQ(file, 0u);
    EXPECT_EQ(boot_no, 3u);
    unsigned no0 = 0, no1 = 0;
    for (unsigned boot = 1; boot <= 10; boot++) {
        xnu_save_pick_file(no0, no1, &file, &boot_no);
        EXPECT_EQ(boot_no, boot);
        const unsigned newer = file == 0 ? no1 : no0;
        EXPECT_LT(file == 0 ? no0 : no1, newer + 1) << "the boot takes the older file";
        (file == 0 ? no0 : no1) = boot_no;
    }
}

TEST_F(SaveTest, TwoBootsKeepTheirOwnUuidsAndNumbers)
{
    const xnu_save_header_view a = xnu_save_header_get(Build(C.first, 0, "x\n", "AAAAAAAA", 4).data());
    const xnu_save_header_view b = xnu_save_header_get(Build(C.first, 0, "x\n", "BBBBBBBB", 5).data());
    EXPECT_STRNE(a.boot_uuid, b.boot_uuid);
    EXPECT_NE(a.boot_no, b.boot_no);
}

TEST_F(SaveTest, TheRingNeverTouchesAPinSlotAndWrapsAfter124)
{
    for (unsigned n = 0; n < 1000; n++) {
        const unsigned slot = xnu_save_ring_slot(n);
        EXPECT_GE(slot, C.pins);
        EXPECT_LT(slot, C.slots);
    }
    EXPECT_EQ(xnu_save_ring_slot(0), 4u);
    EXPECT_EQ(xnu_save_ring_slot(123), 127u);
    EXPECT_EQ(xnu_save_ring_slot(124), 4u);
}

TEST_F(SaveTest, NothingIsDueBeforeTheDataVolumeIsMountedAndTheAskIsKept)
{
    xnu_save_mount(false);
    EXPECT_EQ(xnu_save_take(1000, C.first_crash | C.periodic), 0u);
    EXPECT_EQ(xnu_save_take(60000, C.periodic), 0u);
    EXPECT_EQ(xnu_save_counters_get().requests, 0u);
    xnu_save_mount(true);
    EXPECT_EQ(xnu_save_take(61000, 0), C.first_crash | C.periodic);
    EXPECT_EQ(xnu_save_counters_get().pending, 0u);
}

TEST_F(SaveTest, TheFirstWriteIsTheFirstRecordWhateverAskedForIt)
{
    const Outcome o = Request(1000, C.periodic);
    ASSERT_EQ(o.plan.n, 2u);
    EXPECT_EQ(o.plan.slot[0], 0u);
    EXPECT_EQ(o.plan.reason[0], C.first);
    EXPECT_EQ(o.plan.slot[1], 4u);
    EXPECT_EQ(o.plan.reason[1], C.periodic);
}

TEST_F(SaveTest, TheFirstCrashTheFirstExitAndBootCompleteEachKeepTheirOwnSlot)
{
    Request(1000, C.first);
    const Outcome crash = Request(2000, C.first_crash);
    ASSERT_EQ(crash.plan.n, 1u);
    EXPECT_EQ(crash.plan.slot[0], 1u);
    const Outcome exit = Request(3000, C.first_exit);
    EXPECT_EQ(exit.plan.slot[0], 2u);
    const Outcome done = Request(4000, C.boot_complete);
    EXPECT_EQ(done.plan.slot[0], 3u);
    EXPECT_EQ(done.plan.reason[0], C.boot_complete);
    EXPECT_EQ(xnu_save_counters_get().pins_taken, 0xfu);
}

TEST_F(SaveTest, APinTakenOnceIsNeverWrittenAgainHoweverLongTheBootRuns)
{
    unsigned hits[128] = {};
    uint64_t now = 1000;
    Request(now, C.first | C.first_crash | C.first_exit | C.boot_complete);
    for (unsigned n = 0; n < 3000; n++) {
        now += 31000;
        const Outcome o = Request(now, C.periodic | (n % 3 == 0 ? C.first_crash : 0));
        for (unsigned i = 0; i < o.plan.n; i++)
            hits[o.plan.slot[i]]++;
        if (xnu_save_counters_get().disabled)
            break;
    }
    for (unsigned pin = 0; pin < C.pins; pin++)
        EXPECT_EQ(hits[pin], 0u) << "pin " << pin;
    const xnu_save_counters c = xnu_save_counters_get();
    EXPECT_GT(c.ring_writes, 124u) << "the ring wrapped";
}

TEST_F(SaveTest, ACrashBurstIsOneRecordUntilTheGapPasses)
{
    Request(1000, C.first);
    EXPECT_NE(Request(2000, C.crash).reasons, 0u);
    EXPECT_EQ(Request(2500, C.crash).reasons, 0u);
    EXPECT_EQ(Request(5000, 0).reasons, 0u);
    EXPECT_EQ(xnu_save_counters_get().pending, C.crash);
    EXPECT_EQ(Request(2000 + C.event_gap_ms, 0).reasons, C.crash);
}

TEST_F(SaveTest, EventsStopAtTheCapAndAreCountedAsDropped)
{
    Request(1000, C.first);
    uint64_t now = 10000;
    for (unsigned n = 0; n < C.event_max; n++) {
        now += C.event_gap_ms;
        EXPECT_EQ(Request(now, C.exit).reasons, C.exit);
    }
    now += C.event_gap_ms;
    EXPECT_EQ(Request(now, C.exit | C.crash).reasons, 0u);
    const xnu_save_counters c = xnu_save_counters_get();
    EXPECT_EQ(c.event_writes, C.event_max);
    EXPECT_GE(c.dropped, 1u);
    EXPECT_EQ(c.pending & (C.crash | C.exit), 0u);
    now += C.period_ms;
    EXPECT_EQ(Request(now, C.periodic).reasons, C.periodic) << "the periodic record still goes";
}

TEST_F(SaveTest, TheTotalIsCappedAndThenTheWritesEnd)
{
    uint64_t now = 1000;
    unsigned written = 0;
    for (unsigned n = 0; n < C.writes_max + 10; n++) {
        now += C.period_ms;
        written += Request(now, C.periodic).plan.n;
    }
    const xnu_save_counters c = xnu_save_counters_get();
    EXPECT_TRUE(c.disabled);
    EXPECT_LE(c.writes, C.writes_max);
    EXPECT_GE(c.writes, C.writes_max - 1);
    EXPECT_EQ(Request(now + C.period_ms, C.first_crash).reasons, 0u);
    (void)written;
}

TEST_F(SaveTest, AFailedWriteIsCountedWithItsErrnoAndStageAndWaitsToRetry)
{
    const Outcome failed = Request(1000, C.first, 28, C.slot_bytes > 0 ? 3 : 0);
    ASSERT_NE(failed.reasons, 0u);
    xnu_save_counters c = xnu_save_counters_get();
    EXPECT_EQ(c.requests, 1u);
    EXPECT_EQ(c.ok, 0u);
    EXPECT_EQ(c.failed, 1u);
    EXPECT_EQ(c.consecutive_fails, 1u);
    EXPECT_EQ(c.last_errno, 28);
    EXPECT_EQ(c.last_stage, 3);
    EXPECT_EQ(c.retry_at_ms, 1000u + C.retry_ms);
    EXPECT_EQ(c.pins_taken, 0u) << "a pin that did not reach the file is still to be written";
    EXPECT_EQ(Request(1000 + C.retry_ms - 1, 0).reasons, 0u);
    const Outcome retried = Request(1000 + C.retry_ms, 0);
    EXPECT_EQ(retried.reasons, failed.reasons);
    c = xnu_save_counters_get();
    EXPECT_EQ(c.ok, 1u);
    EXPECT_EQ(c.consecutive_fails, 0u);
    EXPECT_EQ(c.retry_at_ms, 0u);
    EXPECT_EQ(c.pins_taken & 1u, 1u);
}

TEST_F(SaveTest, AnFsyncFailureCountsAsAFailureAndTheRecordsAreAskedForAgain)
{
    const Outcome o = Request(1000, C.first_crash, 5, 4, 5);
    ASSERT_NE(o.reasons, 0u);
    const xnu_save_counters c = xnu_save_counters_get();
    EXPECT_EQ(c.failed, 1u);
    EXPECT_EQ(c.last_fsync, 5);
    EXPECT_EQ(c.last_stage, 4);
    EXPECT_NE(c.pending & C.first_crash, 0u);
    const Outcome again = Request(1000 + C.retry_ms, 0);
    EXPECT_NE(again.reasons & C.first_crash, 0u);
    const xnu_save_plan plan = again.plan;
    ASSERT_GT(plan.n, 0u);
    EXPECT_NE(plan.slot[plan.n - 1], 1u) << "the pin the first try wrote is not overwritten, the ring takes the repeat";
}

TEST_F(SaveTest, AShortWriteIsCounted)
{
    Request(1000, C.first, 5, 3, 0, true);
    const xnu_save_counters c = xnu_save_counters_get();
    EXPECT_EQ(c.shorts, 1u);
    EXPECT_EQ(c.failed, 1u);
}

TEST_F(SaveTest, OnlyTheSlotsThatWereNotWrittenAreAskedForAgain)
{
    // The first write is two slots (the first record and a ring record); the second slot failed.
    const Outcome o = Request(1000, C.periodic, 5, 3, 0, false, 1);
    ASSERT_EQ(o.plan.n, 2u);
    const xnu_save_counters c = xnu_save_counters_get();
    EXPECT_EQ(c.pins_taken, 1u);
    EXPECT_EQ(c.pending, C.periodic);
    EXPECT_EQ(c.ring_writes, 0u);
}

TEST_F(SaveTest, FiveFailuresInARowEndTheWritesForTheBoot)
{
    uint64_t now = 1000;
    for (unsigned n = 0; n < C.fails_max; n++) {
        EXPECT_NE(Request(now, C.periodic, 5, 2).reasons, 0u) << n;
        now += C.retry_ms;
    }
    const xnu_save_counters c = xnu_save_counters_get();
    EXPECT_TRUE(c.disabled);
    EXPECT_EQ(c.requests, C.fails_max);
    EXPECT_EQ(c.failed, C.fails_max);
    EXPECT_EQ(Request(now + 600000, C.first_crash | C.periodic).reasons, 0u);
    EXPECT_EQ(xnu_save_counters_get().requests, C.fails_max);
}

TEST_F(SaveTest, ASuccessBetweenFailuresStartsTheCountAgain)
{
    uint64_t now = 1000;
    for (unsigned n = 0; n < C.fails_max - 1; n++) {
        Request(now, C.periodic, 5, 2);
        now += C.retry_ms;
    }
    EXPECT_NE(Request(now, 0).reasons, 0u);
    now += C.period_ms;
    for (unsigned n = 0; n < C.fails_max - 1; n++) {
        Request(now, C.periodic, 5, 2);
        now += C.retry_ms;
    }
    EXPECT_FALSE(xnu_save_counters_get().disabled);
}

TEST_F(SaveTest, TheHeaderOfTheNextRecordSaysHowTheWritesBeforeItWent)
{
    Request(1000, C.first);
    Request(2000 + C.event_gap_ms, C.crash, 5, 3, 0, true);
    Request(2000 + C.retry_ms + C.event_gap_ms, 0);
    const Slot s = Build(C.periodic, 5);
    const xnu_save_header_view h = xnu_save_header_get(s.data());
    EXPECT_EQ(h.requests, 3u);
    EXPECT_EQ(h.ok, 2u);
    EXPECT_EQ(h.failed, 1u);
    EXPECT_EQ(h.shorts, 1u);
    EXPECT_EQ(h.last_errno, 5);
    EXPECT_EQ(h.last_stage, 3);
    EXPECT_EQ(h.consecutive_fails, 0u);
    EXPECT_GT(h.last_io_ms, 0u);
}

TEST_F(SaveTest, ABodyThatDoesNotFitEndsAtAWholeLineAndSaysSo)
{
    char out[64];
    bool cut = false;
    const std::string stall(40, 'x');
    const char *lines[] = {stall.c_str()};
    const size_t n = xnu_save_compose(out, sizeof(out), &cut, lines, 1);
    EXPECT_TRUE(cut);
    EXPECT_LT(n, sizeof(out));
    EXPECT_EQ(out[n - 1], '\n');
}

TEST_F(SaveTest, TheFullBodyHoldsThePagesEveryNameEverySignatureAndTheStallLinesInASlot)
{
    for (unsigned n = 0; n < 20; n++) {
        char name[20];
        std::snprintf(name, sizeof(name), "proc%u", n);
        xnu_save_tally_exit(name, 100 + static_cast<int>(n), 0, 0);
        xnu_save_tally_crash(name, 100 + static_cast<int>(n), 11, 0x180000000ull + n * 0x1000);
    }
    xnu_save_tally_exit("backboardd", 58, 6, 0);
    xnu_save_tally_crash("SpringBoard", 26, 11, 0x19892eac4ull);
    std::string stall(590, 's');
    const char *lines[] = {stall.c_str(), stall.c_str(), stall.c_str(), stall.c_str(), stall.c_str(), stall.c_str()};
    std::vector<char> out(C.body_bytes + 1);
    bool cut = true;
    const size_t n = xnu_save_compose(out.data(), C.body_bytes, &cut, lines, 6);
    const std::string body(out.data(), n);
    EXPECT_FALSE(cut);
    EXPECT_LT(n, C.body_bytes);
    for (const char *needle : {"PAGE 1", "PAGE 2", "PAGE 3", "NAMES", "SIGNATURES", "STALL", "proc0 E1 C1", "SpringBoard",
                               "UNLISTED EXIT", "FIRST proc0", "X1 NAMES"})
        EXPECT_NE(body.find(needle), std::string::npos) << needle;
    EXPECT_EQ(switch_ios::test::Count(body, std::string(590, 's')), C.stall_lines) << "the last five stall lines";
}

TEST_F(SaveTest, TheStallRingKeepsTheLastFiveLinesOldestFirstAndWritesOnlyInsideItsRows)
{
    xnu_save_stall_reset();
    for (unsigned n = 1; n <= C.stall_lines + 3; n++) {
        const std::string line = "stall " + std::to_string(n);
        xnu_save_stall_push(line.c_str());
        EXPECT_EQ(xnu_save_stall_count(), n < C.stall_lines ? n : C.stall_lines);
    }
    for (unsigned i = 0; i < C.stall_lines; i++)
        EXPECT_EQ(std::string(xnu_save_stall_row(i)), "stall " + std::to_string(i + 4)) << i;
    EXPECT_TRUE(xnu_save_stall_guards_intact());
}

TEST_F(SaveTest, ALongStallLineIsCutToItsRowWithItsTerminatorAndTouchesNothingElse)
{
    xnu_save_stall_reset();
    const std::string longer(C.stall_bytes * 3, 'L');
    for (unsigned n = 0; n < C.stall_lines + 2; n++)
        xnu_save_stall_push(longer.c_str());
    for (unsigned i = 0; i < C.stall_lines; i++)
        EXPECT_EQ(std::strlen(xnu_save_stall_row(i)), C.stall_bytes - 1) << i;
    xnu_save_stall_push("short");
    EXPECT_STREQ(xnu_save_stall_row(C.stall_lines - 1), "short");
    EXPECT_EQ(std::strlen(xnu_save_stall_row(C.stall_lines - 2)), C.stall_bytes - 1);
    EXPECT_TRUE(xnu_save_stall_guards_intact());
}

TEST(SaveGate, OnlyTheEristaRowPasses)
{
    EXPECT_TRUE(xnu_save_board_allows("erista"));
    EXPECT_FALSE(xnu_save_board_allows("oled"));
    EXPECT_FALSE(xnu_save_board_allows("unknown"));
    EXPECT_FALSE(xnu_save_board_allows(""));
    EXPECT_FALSE(xnu_save_board_allows(nullptr));
    EXPECT_FALSE(xnu_save_board_allows("Erista"));
}

// ---- the source -------------------------------------------------------------------------------------------------------

TEST(SaveSource, TheWholeFileIsDebugOnlyAndIsBuiltIntoTheExitObject)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    const auto debug = save.find("#if DEVELOPMENT || DEBUG");
    ASSERT_NE(debug, std::string::npos);
    EXPECT_LT(debug, save.find("static "));
    EXPECT_LT(debug, save.find("save_gate"));
    EXPECT_NE(save.rfind("#endif /* DEVELOPMENT || DEBUG */"), std::string::npos);
    const std::string objects = switch_ios::test::SourceText("../switch/objects.bzl");
    EXPECT_NE(objects.find("(\"bsd/kern/kern_exit.c\", \"diag/save.c\", [])"), std::string::npos);
}

TEST(SaveSource, ItIsOffUnlessTheBootArgIsOneAndTheDeviceTreeNamesAnErista)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    const std::string gate = switch_ios::test::Body(save, "static bool save_gate(void)");
    const auto arg = gate.find("PE_parse_boot_argn(\"switch-status-file\"");
    const auto tree = gate.find("SecureDTLookupEntry");
    const auto board = gate.find("switch_save_board_allows(switch_board_by_compatible(");
    ASSERT_NE(arg, std::string::npos);
    ASSERT_NE(board, std::string::npos);
    EXPECT_LT(arg, tree);
    EXPECT_LT(tree, board);
    EXPECT_NE(gate.find("word != 1"), std::string::npos);
    const std::string exec = switch_ios::test::Body(save, "void switch_save_exec(void)");
    EXPECT_LT(exec.find("save_gate()"), exec.find("thread_call_allocate_with_options"));
    EXPECT_LT(exec.find("thread_call_allocate_with_options"), exec.find("os_atomic_store(&save_enabled, 1"));
}

TEST(SaveSource, NoHookDoesFileIoOrWaitsAndEachReturnsWhenNotEnabled)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    for (const char *signature : {"void switch_save_data_mounted(void)", "void switch_save_note_crash(void)",
                                  "void switch_save_note_exit(const char *name)", "void switch_save_stall_note(const char *text)"}) {
        const std::string body = switch_ios::test::Body(save, signature);
        for (const char *forbidden : {"vnode_", "vn_rdwr", "VNOP_", "thread_call_enter", "IOSleep", "msleep", "os_log", "printf"})
            EXPECT_EQ(body.find(forbidden), std::string::npos) << signature << " " << forbidden;
    }
    for (const char *signature :
         {"void switch_save_note_crash(void)", "void switch_save_note_exit(const char *name)", "void switch_save_stall_note(const char *text)"}) {
        EXPECT_NE(switch_ios::test::Body(save, signature).find("save_enabled"), std::string::npos) << signature;
    }
}

TEST(SaveSource, FileIoIsOnlyInTheWriterAndNoLockIsHeldAcrossIt)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    const std::string look = switch_ios::test::Body(save, "void switch_save_look(");
    for (const char *forbidden : {"vnode_", "vn_rdwr", "VNOP_"})
        EXPECT_EQ(look.find(forbidden), std::string::npos) << forbidden;
    std::size_t at = 0;
    unsigned locks = 0;
    while ((at = save.find("lck_spin_lock(&save_lock);", at)) != std::string::npos) {
        const std::size_t end = save.find("lck_spin_unlock(&save_lock);", at);
        ASSERT_NE(end, std::string::npos);
        const std::string held = save.substr(at + 26, end - at - 26);
        for (const char *forbidden : {"vnode_", "vn_rdwr", "VNOP_", "os_log", "printf", "thread_call", "kalloc", "lck_"})
            EXPECT_EQ(held.find(forbidden), std::string::npos) << forbidden;
        locks++;
        at = end;
    }
    EXPECT_EQ(locks, 4u);
    EXPECT_NE(save.find("THREAD_CALL_PRIORITY_LOW, THREAD_CALL_OPTIONS_ONCE"), std::string::npos);
}

TEST(SaveSource, NoCopyInTheFileWritesALargerSizeThanTheRowItNames)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    EXPECT_EQ(save.find("memmove("), std::string::npos) << "the ring moves a row at a time (switch_save_stall_push)";
    EXPECT_NE(save.find("switch_save_stall_push(save_pub.stall, &save_pub.stalls, text);"), std::string::npos);
    const std::string header = switch_ios::test::SourceText("../switch/diag/save.h");
    EXPECT_EQ(header.find("memmove("), std::string::npos);
    EXPECT_NE(header.find("memcpy(ring[i - 1u], ring[i], SWITCH_SAVE_STALL_BYTES);"), std::string::npos);
}

TEST(SaveSource, NothingInTheFilePanicsAndTheWriterCountsInsteadOfStopping)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    for (const char *forbidden : {"panic(", "assert(", "kernel_debug_string", "while (", "for (;;)"})
        EXPECT_EQ(save.find(forbidden), std::string::npos) << forbidden;
    const std::string writer = switch_ios::test::Body(save, "static void save_writer(__unused thread_call_param_t p0");
    EXPECT_NE(writer.find("switch_save_result("), std::string::npos);
    EXPECT_NE(writer.find("save_io_since_ms"), std::string::npos);
}

TEST(SaveSource, AWriterThatNeverReturnsLeavesTheLookAndTheOtherDiagnosticsRunning)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    const std::string look = switch_ios::test::Body(save, "void switch_save_look(");
    EXPECT_NE(look.find("thread_call_enter(save_call)"), std::string::npos) << "enter returns at once while the call runs";
    EXPECT_NE(look.find("in I/O for"), std::string::npos) << "the periodic line says the writer is stuck in I/O, and for how long";
    EXPECT_EQ(look.find("lck_mtx"), std::string::npos);
    const std::string status = switch_ios::test::SourceText("../switch/diag/status.c");
    EXPECT_NE(status.find("switch_save_look(pages, &tally_view,"), std::string::npos);
    const std::string crash = switch_ios::test::Body(status, "void switch_status_crash(const char *name)");
    EXPECT_NE(crash.find("switch_save_note_crash();"), std::string::npos);
    const std::string exit = switch_ios::test::Body(status, "void switch_status_exit(");
    EXPECT_NE(exit.find("switch_save_note_exit(name);"), std::string::npos);
    EXPECT_NE(status.find("#define STATUS_MARKS 0"), std::string::npos);
}

TEST(SaveSource, BootCompleteAndTheFirstCrashAndExitAreAskedForOnce)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    EXPECT_NE(save.find("SWITCH_SAVE_BOOT_COMPLETE"), std::string::npos);
    EXPECT_NE(save.find("boot_complete_ms != 0 && !boot_complete_seen"), std::string::npos);
    EXPECT_NE(save.find("before == 0 ? SWITCH_SAVE_FIRST_CRASH : SWITCH_SAVE_CRASH"), std::string::npos);
    EXPECT_NE(save.find("before == 0 ? SWITCH_SAVE_FIRST_EXIT : SWITCH_SAVE_EXIT"), std::string::npos);
    EXPECT_NE(save.find("slot == SWITCH_STATUS_BACKBOARDD || slot == SWITCH_STATUS_SPRINGBOARD"), std::string::npos);
}

TEST(SaveSource, TheStallReportsAreKeptAfterTheirLocksAreReleased)
{
    const std::string stall = switch_ios::test::SourceText("../switch/diag/stall.c");
    EXPECT_EQ(switch_ios::test::Count(stall, "switch_save_stall_note(l.text);"), 2u);
    const auto note = stall.find("switch_save_stall_note(l.text);");
    const auto release = stall.rfind("simple_unlock(&stall_lock);", note);
    ASSERT_NE(release, std::string::npos);
    EXPECT_LT(release, note);
}

TEST(SaveSource, TheKernelCallsItOnlyOnceDataIsMountedAndAddsNoPanic)
{
    for (const char *tree : {"../xnu-10063.141.1/bsd/kern/kern_exec.c", "../xnu-12377.121.6/bsd/kern/kern_exec.c"}) {
        const std::string exec = switch_ios::test::SourceText(tree);
        const auto mount_panic = exec.find("panic(\"offline scratch Data mount failed: %d\", data_error);");
        const auto nvram = exec.find("(void)switch_nvram_data_mounted();");
        const auto save = exec.find("switch_save_data_mounted();");
        ASSERT_NE(mount_panic, std::string::npos);
        ASSERT_NE(save, std::string::npos);
        EXPECT_LT(mount_panic, nvram) << tree;
        EXPECT_LT(nvram, save) << tree;
        EXPECT_EQ(switch_ios::test::Count(exec, "switch_save_data_mounted();"), 1u) << tree;
        EXPECT_EQ(exec.substr(nvram, save - nvram), "(void)switch_nvram_data_mounted();\n#if DEVELOPMENT || DEBUG\n\textern void switch_save_data_mounted(void);\n\t") << tree;
    }
}
