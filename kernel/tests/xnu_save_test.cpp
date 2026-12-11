// kernel/switch/diag/save.h, the decisions of SwitchSave: the 8 KiB record a status file holds (version 2, and run 6's version 1),
// which slot a write takes, the pinned early records, the event limits, what failed I/O does to the writes after it, the body
// and its worst case. xnu_save_source_test.cpp reads save.c as text.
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

namespace {
std::string ComposeBody(bool load, const xnu_save_machine &m, unsigned stalls, size_t stall_len, bool *cut)
{
    std::vector<char> out(C.body_bytes + 1);
    const std::string stall(stall_len, 's');
    const char *lines[] = {stall.c_str(), stall.c_str(), stall.c_str(), stall.c_str(), stall.c_str()};
    const size_t n = load ? xnu_save_compose_load(out.data(), C.body_bytes, cut, lines, stalls, &m)
                          : xnu_save_compose(out.data(), C.body_bytes, cut, lines, stalls);
    return std::string(out.data(), n);
}

uint32_t Word(const Slot &s, size_t at)
{
    uint32_t v;
    std::memcpy(&v, s.data() + at, sizeof(v));
    return v;
}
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

TEST_F(SaveTest, TheHeaderCarriesTheLastRequestsPhasesAtTheirOffsets)
{
    const xnu_save_phases p = {.wait_us = 250000, .open_us = 1200, .write_us = 3400, .fsync_us = 4189000, .close_us = 80,
                               .cpu_us = 6100, .runq_us = 120000};
    xnu_save_phases_note(&p);
    const Slot s = Build(C.periodic, 5);
    const xnu_save_header_view h = xnu_save_header_get(s.data());
    EXPECT_EQ(h.version, 2u);
    EXPECT_EQ(h.io_wait_us, 250000u);
    EXPECT_EQ(h.io_open_us, 1200u);
    EXPECT_EQ(h.io_write_us, 3400u);
    EXPECT_EQ(h.io_fsync_us, 4189000u);
    EXPECT_EQ(h.io_close_us, 80u);
    EXPECT_EQ(h.io_cpu_us, 6100u);
    EXPECT_EQ(h.io_runq_us, 120000u);
    EXPECT_EQ(Word(s, 208), 250000u) << "the Mac reader reads them from 208, in this order";
    EXPECT_EQ(Word(s, 220), 4189000u);
    EXPECT_EQ(Word(s, 232), 120000u);
    EXPECT_EQ(Word(s, 236), 0u) << "the rest of the 256 bytes is still reserved";
    EXPECT_EQ(xnu_save_check(s.data()), 1);
}

TEST_F(SaveTest, ARecordWithNoPhasesYetHasThemZero)
{
    const Slot s = Build(C.first, 0);
    const xnu_save_header_view h = xnu_save_header_get(s.data());
    EXPECT_EQ(h.io_fsync_us + h.io_cpu_us + h.io_runq_us + h.io_wait_us, 0u);
}

TEST_F(SaveTest, RunSixsVersionOneRecordsStillCheckAndTheirPhasesReadAsZero)
{
    const xnu_save_phases p = {.wait_us = 9, .open_us = 9, .write_us = 9, .fsync_us = 9, .close_us = 9, .cpu_us = 9, .runq_us = 9};
    xnu_save_phases_note(&p);
    Slot s = Build(C.periodic, 5);
    xnu_save_make_v1(s.data());
    EXPECT_EQ(xnu_save_check(s.data()), 1) << "a v1 record is whole";
    const xnu_save_header_view h = xnu_save_header_get(s.data());
    EXPECT_EQ(h.version, 1u);
    EXPECT_EQ(h.io_fsync_us, 0u);
    EXPECT_EQ(h.seq, 1u);
    Slot v3 = Build(C.periodic, 5);
    v3[8] = 3;
    EXPECT_EQ(xnu_save_check(v3.data()), 2) << "a version this code does not know is not a record";
    Slot v0 = Build(C.periodic, 5);
    v0[8] = 0;
    EXPECT_EQ(xnu_save_check(v0.data()), 2);
}

TEST_F(SaveTest, TheLoadLinesCarryTheProcessesTheCardAndTheDisplayWhenThereAreSome)
{
    xnu_save_procs_reset();
    xnu_save_proc_put("lsd", 100, true, 64653, 40, 30100);
    xnu_save_proc_put("datamigrator", 104, false, 55, 0, 0);
    const xnu_save_machine m = {.sd_known = true, .sd_requests = 12345, .sd_mib = 456, .sd_busy_ms = 5200, .sd_wall_ms = 95000,
                                .sd_max_latency_us = 5000, .sd_errors = 0, .display_known = true, .frame_end_why = 3};
    bool cut = true;
    const std::string body = ComposeBody(true, m, 0, 0, &cut);
    EXPECT_FALSE(cut);
    for (const char *needle : {"\nLOAD\n", "PROC lsd 100 CPU 64653 MS +40 IN 30100 MS\n", "PROC datamigrator 104 CPU 55 FIRST MS\n",
                               "SD RQ 12345 MIB 456 BUSY 5200 OF 95000 MS MAXLAT 5000 US ERR 0\n", "FEWHY 3\n"})
        EXPECT_NE(body.find(needle), std::string::npos) << needle;
    EXPECT_LT(body.find("PAGE 3"), body.find("\nLOAD\n"));
    EXPECT_LT(body.find("\nLOAD\n"), body.find("\nNAMES\n")) << "before the lists that grow in a crash storm";
    xnu_save_machine none = {};
    const std::string bare = ComposeBody(true, none, 0, 0, &cut);
    EXPECT_NE(bare.find("SD NONE\n"), std::string::npos);
    EXPECT_NE(bare.find("FEWHY NONE\n"), std::string::npos);
    const std::string without = ComposeBody(false, none, 0, 0, &cut);
    EXPECT_EQ(without.find("LOAD"), std::string::npos) << "run 6's body is unchanged when there is no machine";
    xnu_save_procs_reset();
}

TEST_F(SaveTest, ARoundOfTheSameNameReplacesItsRowAndASeventhNameIsDropped)
{
    xnu_save_procs_reset();
    xnu_save_proc_put("lsd", 100, false, 10, 0, 0);
    xnu_save_proc_put("lsd", 100, true, 70, 60, 30000);
    EXPECT_EQ(xnu_save_procs_count(), 1u);
    for (const char *name : {"a", "b", "c", "d", "e", "f"})
        xnu_save_proc_put(name, 1, false, 1, 0, 0);
    EXPECT_EQ(xnu_save_procs_count(), 6u);
    xnu_save_machine m = {};
    bool cut = false;
    const std::string body = ComposeBody(true, m, 0, 0, &cut);
    EXPECT_NE(body.find("PROC lsd 100 CPU 70 MS +60 IN 30000 MS"), std::string::npos);
    EXPECT_EQ(body.find("PROC f "), std::string::npos);
    xnu_save_procs_reset();
}

TEST_F(SaveTest, TheWorstBodyWithTheLoadLinesStillFitsInASlot)
{
    for (unsigned n = 0; n < 20; n++) {
        char name[20];
        std::snprintf(name, sizeof(name), "proc%u", n);
        xnu_save_tally_exit(name, 100 + static_cast<int>(n), 0, 0);
        xnu_save_tally_crash(name, 100 + static_cast<int>(n), 11, 0x180000000ull + n * 0x1000);
    }
    xnu_save_procs_reset();
    for (const char *name : {"abcdefghijklmno", "bcdefghijklmnop", "cdefghijklmnopq", "defghijklmnopqr", "efghijklmnopqrs",
                             "fghijklmnopqrst"})
        xnu_save_proc_put(name, 2147483647, true, UINT64_MAX, UINT64_MAX, UINT64_MAX);
    const xnu_save_machine m = {.sd_known = true, .sd_requests = UINT64_MAX, .sd_mib = UINT64_MAX, .sd_busy_ms = UINT64_MAX,
                                .sd_wall_ms = UINT64_MAX, .sd_max_latency_us = UINT64_MAX, .sd_errors = UINT64_MAX,
                                .display_known = true, .frame_end_why = 127};
    bool cut = true;
    const std::string body = ComposeBody(true, m, 5, C.stall_bytes - 1, &cut);
    EXPECT_FALSE(cut) << "worst case " << body.size() << " of " << C.body_bytes;
    EXPECT_LT(body.size(), C.body_bytes);
    EXPECT_EQ(switch_ios::test::Count(body, std::string(C.stall_bytes - 1, 's')), C.stall_lines);
    xnu_save_procs_reset();
}
