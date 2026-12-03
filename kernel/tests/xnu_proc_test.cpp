// kernel/switch/diag/proc.h, the decisions of SwitchProc: when a round is due, how many lines it may write, which
// processes and threads it looks at and when a thread prints again; and proc.c's references and gating as text.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "bazel/testing/source_text.h"
#include "xnu_proc_harness.h"

namespace {
constexpr uint64_t kSec = 1000000000ull;
constexpr int kNone = 0, kEvent = 1, kHeartbeat = 2;
constexpr int kRunning = 0, kRunnable = 1, kBlocked = 2, kIdle = 3, kParked = 4;

class Proc : public testing::Test {
protected:
    void SetUp() override
    {
        xnu_proc_clock_reset();
        xnu_proc_budget_reset();
        xnu_proc_seen_reset();
        xnu_proc_pids_reset();
        lim = xnu_proc_limits_get();
    }
    xnu_proc_limits lim{};
};

xnu_proc_thread Thread(uint64_t tid, int state, uint64_t blockedNs = 0, uint64_t cpuNs = 0, uint64_t fp = 0)
{
    return {tid, state, blockedNs, cpuNs, fp != 0 ? fp : tid};
}
}  // namespace

TEST_F(Proc, NoRoundBeforeAProcessOfInterestStarted)
{
    EXPECT_EQ(xnu_proc_clock_due(1000 * kSec, true, 0), kNone);
}

TEST_F(Proc, HeartbeatEveryThirtySecondsAndNotMoreOftenThanTheLimit)
{
    xnu_proc_clock_first(10 * kSec);
    EXPECT_EQ(xnu_proc_clock_due(20 * kSec, false, 0), kNone);
    unsigned beats = 0;
    for (uint64_t t = 11; t < 2000; t++) {
        if (xnu_proc_clock_due(t * kSec, false, 0) == kHeartbeat) {
            beats++;
        }
    }
    EXPECT_EQ(beats, lim.heartbeats);
}

TEST_F(Proc, HeartbeatsCoverAHold600Run)
{
    // About 25 s of boot and 600 s of hold, and a little more.
    EXPECT_GE(lim.heartbeats * lim.heartbeat_ns, 700 * kSec);
}

TEST_F(Proc, EventsRespectTheGapAndAreOwedNotLost)
{
    xnu_proc_clock_first(1 * kSec);
    EXPECT_EQ(xnu_proc_clock_due(100 * kSec, true, 0), kEvent);
    // An event inside the gap is served once the gap has passed, even if no event is reported then.
    EXPECT_EQ(xnu_proc_clock_due(103 * kSec, true, 0), kNone);
    EXPECT_EQ(xnu_proc_clock_due(105 * kSec, false, 0), kNone);
    EXPECT_EQ(xnu_proc_clock_due(110 * kSec, false, 0), kEvent);
    EXPECT_EQ(xnu_proc_clock_due(112 * kSec, false, 0), kNone);
}

TEST_F(Proc, NoTwoRoundsCloserThanTheGap)
{
    xnu_proc_clock_first(1 * kSec);
    uint64_t last = 0;
    for (uint64_t ms = 2000; ms < 400000; ms += 250) {
        const uint64_t now = ms * 1000000ull;
        if (xnu_proc_clock_due(now, ms % 3000 == 0, 0) != kNone) {
            if (last != 0) {
                EXPECT_GE(now - last, lim.gap_ns);
            }
            last = now;
        }
    }
}

TEST_F(Proc, EventRoundsAreCapped)
{
    xnu_proc_clock_first(1 * kSec);
    unsigned events = 0;
    for (uint64_t t = 20; t < 3000; t += 11) {
        if (xnu_proc_clock_due(t * kSec, true, 0) == kEvent) {
            events++;
        }
    }
    EXPECT_EQ(events, lim.events);
}

TEST_F(Proc, StopsAMinuteAfterBootComplete)
{
    xnu_proc_clock_first(1 * kSec);
    const uint64_t boot = 200 * kSec;
    EXPECT_NE(xnu_proc_clock_due(boot + 30 * kSec, true, boot), kNone);
    EXPECT_EQ(xnu_proc_clock_due(boot + lim.after_boot_ns, true, boot), kNone);
    EXPECT_EQ(xnu_proc_clock_due(boot + 500 * kSec, true, boot), kNone);
}

TEST_F(Proc, BudgetGrantsWhatIsLeftThenNothingAndNoticesOnce)
{
    EXPECT_FALSE(xnu_proc_budget_notice());
    unsigned total = 0;
    for (unsigned i = 0; i < lim.lines_total; i += 7) {
        total += xnu_proc_budget_take(lim.early_rounds + 1, 7);  // late rounds may use all of it
    }
    EXPECT_EQ(total, lim.lines_total);
    EXPECT_EQ(xnu_proc_budget_take(lim.early_rounds + 1, 5), 0u);
    EXPECT_TRUE(xnu_proc_budget_notice());
    EXPECT_FALSE(xnu_proc_budget_notice());
}

TEST_F(Proc, BusyEarlyRoundsLeaveTheLateOnesTheirLines)
{
    // Every early round asks for a whole round's lines, as a start with many new threads does.
    unsigned early = 0;
    for (unsigned round = 1; round <= lim.early_rounds; round++) {
        early += xnu_proc_budget_take(round, lim.lines_round);
    }
    EXPECT_EQ(early, lim.lines_total - lim.lines_late);
    // After the early rounds the reserve is still there.
    xnu_proc_budget_reset();
    for (unsigned round = 1; round <= lim.early_rounds; round++) {
        xnu_proc_budget_take(round, lim.lines_round);
    }
    unsigned late = 0;
    for (unsigned round = lim.early_rounds + 1; round <= lim.early_rounds + 20; round++) {
        late += xnu_proc_budget_take(round, lim.lines_round);
    }
    EXPECT_EQ(late, lim.lines_late);
    EXPECT_GE(lim.lines_late / lim.lines_round, 4u);  // at least four full rounds after the early ones
}

TEST_F(Proc, EarlyBudgetIsNotMoreThanTheTotalLessTheReserve)
{
    EXPECT_EQ(xnu_proc_budget_take(1, lim.lines_total), lim.lines_total - lim.lines_late);
    EXPECT_EQ(xnu_proc_budget_take(1, 1), 0u);
    EXPECT_EQ(xnu_proc_budget_take(lim.early_rounds, 1), 0u);
    EXPECT_EQ(xnu_proc_budget_take(lim.early_rounds + 1, 1000), lim.lines_late);
}

TEST_F(Proc, ThreadQuotaKeepsEveryProcessOfARoundInsideIt)
{
    EXPECT_EQ(xnu_proc_thread_quota(0), 0u);
    for (unsigned tasks = 1; tasks <= lim.tasks; tasks++) {
        const unsigned quota = xnu_proc_thread_quota(tasks);
        const unsigned more = std::min(quota, lim.more_frames);
        const unsigned cap = xnu_proc_extra_cap(tasks, quota);
        EXPECT_GE(quota, 1u);
        EXPECT_LE(quota, lim.thread_lines);
        // the round line, then for each process its header, its thread lines and its extra lines, the note included
        EXPECT_LE(1 + tasks * (1 + quota + cap), lim.lines_round);
        // room for the second lines of frames and the note, whatever else wants a line
        EXPECT_GE(cap, more + 1);
    }
    EXPECT_EQ(xnu_proc_thread_quota(lim.lines_round), 0u);
}

TEST_F(Proc, ExtraLinesAreWrittenWhileTheyFitAndTheLastLineCountsTheRest)
{
    EXPECT_EQ(xnu_proc_extras_written(0, 3), 0u);
    EXPECT_EQ(xnu_proc_extras_written(3, 3), 3u);  // all fit: no note
    EXPECT_EQ(xnu_proc_extras_written(4, 3), 2u);  // two lines and the note
    EXPECT_EQ(xnu_proc_extras_written(12, 3), 2u);
    EXPECT_EQ(xnu_proc_extras_written(5, 1), 0u);  // only the note
    EXPECT_EQ(xnu_proc_extras_written(5, 0), 0u);
    for (unsigned cap = 0; cap < 8; cap++) {
        for (unsigned wanted = 0; wanted < 16; wanted++) {
            const unsigned written = xnu_proc_extras_written(wanted, cap);
            EXPECT_LE(written + (written < wanted && cap > 0 ? 1u : 0u), std::max(cap, written));
            EXPECT_LE(written, wanted);
        }
    }
}

TEST_F(Proc, WholeProcessStaysInItsShareWhateverTheThreadsWant)
{
    // Worst case for each task count: every picked thread wants a frames line and the first ones a second one.
    for (unsigned tasks = 1; tasks <= lim.tasks; tasks++) {
        const unsigned quota = xnu_proc_thread_quota(tasks);
        const unsigned wanted = quota + std::min(quota, lim.more_frames);
        const unsigned cap = xnu_proc_extra_cap(tasks, quota);
        const unsigned written = xnu_proc_extras_written(wanted, cap);
        const unsigned note = written < wanted && cap > 0 ? 1u : 0u;
        EXPECT_LE(1 + quota + written + note, xnu_proc_share(tasks));
    }
}

TEST_F(Proc, UserFramesGoOnTheLineOnlyWhenTheWholeTextFits)
{
    constexpr unsigned long kMax = 900;  // a line's buffer, with its end
    EXPECT_EQ(xnu_proc_place_frames(300, 0, kMax), 0);  // none read (a thread that never reached user space)
    EXPECT_EQ(xnu_proc_place_frames(kMax, 0, kMax), 0);
    EXPECT_EQ(xnu_proc_place_frames(300, 200, kMax), 1);
    EXPECT_EQ(xnu_proc_place_frames(300, kMax - 300 - 1, kMax), 1);  // fills the buffer but for its end
    EXPECT_EQ(xnu_proc_place_frames(300, kMax - 300, kMax), 2);      // one more would be cut
    EXPECT_EQ(xnu_proc_place_frames(kMax, 200, kMax), 2);            // the line itself was cut
    EXPECT_EQ(xnu_proc_place_frames(880, 200, kMax), 2);             // 911 characters: the cut lines seen
}

TEST_F(Proc, TheWatchedFamilyIsLocationdAndTheOthersAreTheMigrationChain)
{
    const xnu_proc_watch watch = xnu_proc_watch_get();
    EXPECT_EQ(watch.family, xnu_proc_family("locationd"));
    EXPECT_EQ(watch.family + 1, lim.names);
    EXPECT_EQ(watch.from_ns, 350ull * 1000000000ull);
}

TEST_F(Proc, TheWatchedFamilyIsReadOnceEarlyAndThenFromThreeHundredFiftySeconds)
{
    const xnu_proc_watch watch = xnu_proc_watch_get();
    const uint64_t s = 1000000000ull;
    EXPECT_TRUE(xnu_proc_eligible(watch.family, 0, 1 * s));         // first sight, right after boot start
    EXPECT_TRUE(xnu_proc_eligible(watch.family, 0, 200 * s));       // first sight late: still read
    EXPECT_FALSE(xnu_proc_eligible(watch.family, 1, 15 * s));       // already read, too early
    EXPECT_FALSE(xnu_proc_eligible(watch.family, 7, 349 * s + 999999999ull));
    EXPECT_TRUE(xnu_proc_eligible(watch.family, 7, 350 * s));       // from 350 s on, every round
    EXPECT_TRUE(xnu_proc_eligible(watch.family, 7, 583 * s));
    for (unsigned family = 0; family < lim.names; family++) {
        if (family != watch.family) {
            EXPECT_TRUE(xnu_proc_eligible(family, 9, 15 * s)) << family;  // the chain is always looked at
        }
    }
}

TEST_F(Proc, TheWatchedProcessAddsItsLinesAndTheChainKeepsItsShare)
{
    const xnu_proc_watch watch = xnu_proc_watch_get();
    EXPECT_EQ(xnu_proc_round_lines(false), lim.lines_round);
    EXPECT_EQ(xnu_proc_round_lines(true), lim.lines_round + watch.lines);
    // what the chain gets does not depend on the watched process: six places (five names and one more of the many)
    // had 7 lines each before it, and still do
    EXPECT_EQ(xnu_proc_share(6), 7u);
    EXPECT_EQ(xnu_proc_thread_quota(5), 5u);
    // the watched process's whole turn fits in the lines it adds: header, thread lines, frame lines and the note
    const unsigned quota = xnu_proc_quota_in(watch.lines);
    const unsigned cap = xnu_proc_extras_in(watch.lines, quota);
    EXPECT_GE(quota, 3u);
    EXPECT_GE(cap, std::min(quota, lim.more_frames) + 1);
    const unsigned wanted = quota + std::min(quota, lim.more_frames);
    const unsigned written = xnu_proc_extras_written(wanted, cap);
    const unsigned note = written < wanted && cap > 0 ? 1u : 0u;
    EXPECT_LE(1 + quota + written + note, watch.lines);
}

TEST_F(Proc, SixChainProcessesAndTheWatchedOneAllFitTheRoundsPlaces)
{
    // five names, two more wrappers, and locationd: locationd has its place, and the places go to the older first
    std::vector<int> pid = {50, 60, 70, 80, 90, 71, 72, 63};
    std::vector<unsigned> name = {0, 1, 2, 3, 4, 2, 2, 5};
    std::vector<uint64_t> last = {9, 9, 9, 9, 9, 9, 3, 0};
    unsigned picks[8];
    const unsigned n = xnu_proc_select(pid.data(), name.data(), last.data(), 8, picks, lim.tasks);
    ASSERT_EQ(n, 7u);
    std::set<unsigned> chosen;
    for (unsigned i = 0; i < n; i++) {
        chosen.insert(picks[i]);
    }
    EXPECT_EQ(chosen.count(7), 1u);  // locationd
    EXPECT_EQ(chosen.count(6), 1u);  // the wrapper not reported for longest
    EXPECT_EQ(chosen.count(5), 0u);
    unsigned chain = 0;
    for (unsigned i = 0; i < n; i++) {
        chain += name[picks[i]] != 5;
    }
    EXPECT_EQ(chain, 6u);
}

TEST_F(Proc, TheWatchedProcessKeepsALateRoundInsideTheBudgetThatIsLeft)
{
    // After 350 s every round may write the round's lines and the watched process's: with the 240 lines kept for
    // the rounds after the twelfth, a worst case round of 56 still fits in 4 late rounds, and the total never passes.
    const xnu_proc_watch watch = xnu_proc_watch_get();
    const unsigned worst = xnu_proc_round_lines(true);
    EXPECT_EQ(worst, lim.lines_round + watch.lines);
    unsigned used = 0, late_rounds = 0;
    xnu_proc_budget_reset();
    for (unsigned round = 1; round <= 30; round++) {
        const unsigned got = xnu_proc_budget_take(round, worst);
        used += got;
        late_rounds += round > lim.early_rounds && got == worst;
        EXPECT_LE(used, lim.lines_total);
    }
    EXPECT_EQ(used, lim.lines_total);
    EXPECT_GE(late_rounds, 4u);
}

TEST_F(Proc, SelectGivesEveryNamePresentAPlaceFirst)
{
    // Eight lsd and two of the others: with room for four, one of each name is in.
    std::vector<int> pid;
    std::vector<unsigned> name;
    std::vector<uint64_t> last;
    for (int i = 0; i < 8; i++) {
        pid.push_back(100 + i), name.push_back(3), last.push_back(0);
    }
    pid.push_back(50), name.push_back(0), last.push_back(7);
    pid.push_back(60), name.push_back(1), last.push_back(7);
    pid.push_back(70), name.push_back(2), last.push_back(7);
    unsigned picks[8];
    const unsigned n = xnu_proc_select(pid.data(), name.data(), last.data(), 11, picks, 4);
    ASSERT_EQ(n, 4u);
    std::set<unsigned> names;
    for (unsigned i = 0; i < n; i++) {
        names.insert(name[picks[i]]);
    }
    EXPECT_EQ(names.size(), 4u);
}

TEST_F(Proc, SelectNeverLeavesAProcessOutForGood)
{
    // Twelve wrappers and the other three names, six places a round, reported-longest-ago first: all of them are
    // reported within a few rounds.
    std::vector<int> pid;
    std::vector<unsigned> name;
    std::vector<uint64_t> last;
    for (int i = 0; i < 12; i++) {
        pid.push_back(300 + i), name.push_back(2), last.push_back(0);
    }
    pid.push_back(10), name.push_back(0), last.push_back(0);
    pid.push_back(20), name.push_back(1), last.push_back(0);
    pid.push_back(30), name.push_back(3), last.push_back(0);
    std::map<int, unsigned> seenAt;
    for (uint64_t round = 1; round <= 6; round++) {
        unsigned picks[6];
        const unsigned n = xnu_proc_select(pid.data(), name.data(), last.data(), 15, picks, 6);
        ASSERT_EQ(n, 6u);
        std::set<unsigned> unique(picks, picks + n);
        EXPECT_EQ(unique.size(), n);
        for (unsigned i = 0; i < n; i++) {
            if (!seenAt.count(pid[picks[i]])) {
                seenAt[pid[picks[i]]] = static_cast<unsigned>(round);
            }
            last[picks[i]] = round;
        }
    }
    EXPECT_EQ(seenAt.size(), pid.size());
    EXPECT_LE(seenAt[300 + 11], 4u);  // three wrappers a round beside the other names
    EXPECT_EQ(seenAt[10], 1u);
    EXPECT_EQ(seenAt[20], 1u);
    EXPECT_EQ(seenAt[30], 1u);
}

TEST_F(Proc, SelectHandlesFewerCandidatesThanPlacesAndNone)
{
    const int pid[2] = {5, 6};
    const unsigned name[2] = {0, 0};
    const uint64_t last[2] = {0, 0};
    unsigned picks[6];
    EXPECT_EQ(xnu_proc_select(pid, name, last, 2, picks, 6), 2u);
    EXPECT_EQ(xnu_proc_select(pid, name, last, 0, picks, 6), 0u);
    const int later[2] = {9, 5};
    ASSERT_EQ(xnu_proc_select(later, name, last, 2, picks, 1), 1u);
    EXPECT_EQ(later[picks[0]], 5);  // equally old: the lower pid, so the choice does not depend on list order
    EXPECT_EQ(xnu_proc_select(pid, name, last, 2, picks, 0), 0u);
}

TEST_F(Proc, SelectCapsTheCandidateCount)
{
    std::vector<int> pid(100);
    std::vector<unsigned> name(100, 0);
    std::vector<uint64_t> last(100, 0);
    for (int i = 0; i < 100; i++) {
        pid[i] = i + 1;
    }
    unsigned picks[6];
    const unsigned n = xnu_proc_select(pid.data(), name.data(), last.data(), 100, picks, 6);
    EXPECT_EQ(n, 6u);
    for (unsigned i = 0; i < n; i++) {
        EXPECT_LT(picks[i], lim.candidates);
    }
}

TEST_F(Proc, ClassifyByStateRunLoopAndWorkqueueHint)
{
    EXPECT_EQ(xnu_proc_classify(false, false, false, 0), kRunning);
    EXPECT_EQ(xnu_proc_classify(false, true, false, 0), kRunnable);
    EXPECT_EQ(xnu_proc_classify(true, false, false, 3), kBlocked);
    EXPECT_EQ(xnu_proc_classify(true, false, true, 3), kIdle);
    EXPECT_EQ(xnu_proc_classify(true, false, false, 15), kParked);
    EXPECT_EQ(xnu_proc_classify(true, false, true, 15), kIdle);
}

TEST_F(Proc, FingerprintSeparatesWhatMakesALineDifferent)
{
    const uint64_t base = xnu_proc_fingerprint(2, 3, 0x1000, 77);
    EXPECT_EQ(base, xnu_proc_fingerprint(2, 3, 0x1000, 77));
    EXPECT_NE(base, xnu_proc_fingerprint(1, 3, 0x1000, 77));
    EXPECT_NE(base, xnu_proc_fingerprint(2, 4, 0x1000, 77));
    EXPECT_NE(base, xnu_proc_fingerprint(2, 3, 0x1008, 77));
    EXPECT_NE(base, xnu_proc_fingerprint(2, 3, 0x1000, 78));
}

TEST_F(Proc, ThreadsPickLongestWaitFirstThenBusiestThenLowestId)
{
    std::vector<xnu_proc_thread> t = {
        Thread(1, kBlocked, 5 * kSec, 10), Thread(2, kBlocked, 90 * kSec, 10), Thread(3, kBlocked, 90 * kSec, 500),
        Thread(4, kBlocked, 90 * kSec, 500), Thread(5, kRunnable, 1 * kSec, 0),
    };
    xnu_proc_picked p;
    xnu_proc_pick(t.data(), 5, 100 * kSec, 3, &p);
    ASSERT_EQ(p.n, 3u);
    EXPECT_EQ(t[p.idx[0]].tid, 3u);
    EXPECT_EQ(t[p.idx[1]].tid, 4u);
    EXPECT_EQ(t[p.idx[2]].tid, 2u);
    EXPECT_EQ(p.over, 2u);
}

TEST_F(Proc, IdleAndParkedThreadsAreCountedNotPrinted)
{
    std::vector<xnu_proc_thread> t = {Thread(1, kIdle), Thread(2, kIdle), Thread(3, kParked), Thread(4, kBlocked, kSec),
                                      Thread(5, kParked)};
    xnu_proc_picked p;
    xnu_proc_pick(t.data(), 5, 10 * kSec, 6, &p);
    EXPECT_EQ(p.n, 1u);
    EXPECT_EQ(p.idle, 2u);
    EXPECT_EQ(p.parked, 2u);
    EXPECT_EQ(p.over, 0u);
}

TEST_F(Proc, PrintedThreadsStayQuietUntilTheyChange)
{
    const xnu_proc_thread th = Thread(9, kBlocked, 30 * kSec, 1000000, 42);
    xnu_proc_picked p;
    xnu_proc_pick(&th, 1, 100 * kSec, 6, &p);
    EXPECT_EQ(p.n, 1u);
    xnu_proc_seen_mark(9, 42, 1000000, 100 * kSec);
    xnu_proc_pick(&th, 1, 110 * kSec, 6, &p);
    EXPECT_EQ(p.n, 0u);
    EXPECT_EQ(p.unchanged, 1u);
    // a different wait
    xnu_proc_thread changed = th;
    changed.fingerprint = 43;
    xnu_proc_pick(&changed, 1, 110 * kSec, 6, &p);
    EXPECT_EQ(p.n, 1u);
}

TEST_F(Proc, CpuUseDuringALongWaitPrintsAgainAndTheMinuteReprints)
{
    xnu_proc_seen_mark(9, 42, 5000000, 100 * kSec);
    EXPECT_FALSE(xnu_proc_should_print(9, 42, 5000000 + 99999999ull, 130 * kSec));
    EXPECT_TRUE(xnu_proc_should_print(9, 42, 5000000 + 100000000ull, 130 * kSec));
    EXPECT_FALSE(xnu_proc_should_print(9, 42, 5000000, 159 * kSec));
    EXPECT_TRUE(xnu_proc_should_print(9, 42, 5000000, 160 * kSec));
    // a CPU counter that went backwards or a clock that did is printed rather than trusted
    EXPECT_TRUE(xnu_proc_should_print(9, 42, 4000000, 130 * kSec));
    EXPECT_TRUE(xnu_proc_should_print(9, 42, 5000000, 90 * kSec));
}

TEST_F(Proc, SeenTableReplacesTheOldestWhenFull)
{
    for (uint64_t tid = 1; tid <= 64; tid++) {
        xnu_proc_seen_mark(tid, tid, 0, 100 * kSec + tid);
    }
    xnu_proc_seen_mark(1000, 1, 0, 140 * kSec);
    EXPECT_TRUE(xnu_proc_should_print(1, 1, 0, 150 * kSec));  // tid 1 was the oldest and is forgotten
    EXPECT_FALSE(xnu_proc_should_print(2, 2, 0, 150 * kSec));
    EXPECT_FALSE(xnu_proc_should_print(1000, 1, 0, 150 * kSec));
}

TEST_F(Proc, CpuDeltaBetweenRoundsPerProcess)
{
    EXPECT_FALSE(xnu_proc_note(98, 1, 4000, 10 * kSec).known);
    const xnu_proc_delta d = xnu_proc_note(98, 2, 9000, 40 * kSec);
    ASSERT_TRUE(d.known);
    EXPECT_EQ(d.cpu_ns, 5000u);
    EXPECT_EQ(d.span_ns, 30 * kSec);
    EXPECT_EQ(xnu_proc_last_round(98), 2u);
    EXPECT_EQ(xnu_proc_last_round(99), 0u);
    // a process that restarted under the same pid with less CPU time is a first look
    EXPECT_FALSE(xnu_proc_note(98, 3, 100, 70 * kSec).known);
}

TEST_F(Proc, PidTableForgetsTheOneReportedLongestAgo)
{
    for (int pid = 1; pid <= 32; pid++) {
        xnu_proc_note(pid, static_cast<uint64_t>(pid), 10, kSec);
    }
    xnu_proc_note(500, 40, 10, 2 * kSec);
    EXPECT_EQ(xnu_proc_last_round(1), 0u);
    EXPECT_EQ(xnu_proc_last_round(2), 2u);
    EXPECT_EQ(xnu_proc_last_round(500), 40u);
}

// Names as the kernel has them: a process without a name of its own has its file name cut to 16 characters.
TEST(ProcNames, FullNamesAndTheirShortForms)
{
    EXPECT_EQ(xnu_proc_family("backboardd"), 0u);
    EXPECT_EQ(xnu_proc_family("datamigrator"), 1u);
    EXPECT_EQ(xnu_proc_family("com.apple.datamigrator"), 1u);
    EXPECT_EQ(xnu_proc_family("com.apple.datami"), 1u);  // seen: com.apple.datami[102]
    EXPECT_EQ(xnu_proc_family("migrationpluginwrapper"), 2u);
    EXPECT_EQ(xnu_proc_family("migrationpluginw"), 2u);
    EXPECT_EQ(xnu_proc_family("com.apple.migrationpluginwrapper"), 2u);
    EXPECT_EQ(xnu_proc_family("com.apple.migrat"), 2u);  // seen: com.apple.migrat[130]
    EXPECT_EQ(xnu_proc_family("lsd"), 3u);
    EXPECT_EQ(xnu_proc_family("installcoordinationd"), 4u);
    EXPECT_EQ(xnu_proc_family("installcoordinat"), 4u);  // seen: installcoordinat[297]
    EXPECT_EQ(xnu_proc_family("locationd"), 5u);         // seen: locationd[63]
}

TEST(ProcNames, NoLookAlikeIsTaken)
{
    const xnu_proc_limits lim = xnu_proc_limits_get();
    const char *const others[] = {"",
                                  "lsd2",
                                  "lsdx",
                                  "ls",
                                  "backboard",
                                  "backboardd2",
                                  "datamigratorx",
                                  "com.apple.datam",         // 15 characters: the whole name, not a cut one
                                  "com.apple.datamx",        // 16 characters that are not the alias's start
                                  "com.apple.migrax",
                                  "com.apple.mobile",
                                  "installcoordinax",
                                  "installd",
                                  "locationd2",
                                  "locationpushd",
                                  "location",
                                  "Locationd",
                                  "com.apple.datamigratorx", // longer than 16: whole names must be equal
                                  "SpringBoard",
                                  "migrationpluginwrapperx"};
    for (const char *name : others) {
        EXPECT_EQ(xnu_proc_family(name), lim.names) << name;
    }
}

// The code that cannot run on the host: what it takes it gives back, and nothing of it is in a release kernel.
TEST(ProcSource, EveryReferenceTakenIsDropped)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/proc.c");
    auto count = [&](const std::string &needle) {
        size_t n = 0;
        for (size_t at = source.find(needle); at != std::string::npos; at = source.find(needle, at + 1)) {
            n++;
        }
        return n;
    };
    EXPECT_EQ(count("task_reference("), 1u);
    EXPECT_EQ(count("task_deallocate("), 2u);  // the unpicked ones, then each reported one
    EXPECT_EQ(count("thread_reference("), 1u);
    EXPECT_EQ(count("thread_deallocate("), 2u);  // a thread that is going away, then each one at the end of its process
    EXPECT_EQ(count("switch_stall_release("), 1u);
    EXPECT_EQ(count("switch_stall_take("), 1u);
}

TEST(ProcSource, ARoundTakesNoReferenceToAProcessItWillNotLookAt)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/proc.c");
    const std::string candidates = switch_ios::test::Body(source, "static unsigned int proc_candidates(");
    const size_t eligible = candidates.find("switch_proc_eligible(name, last_round, now_ns)");
    EXPECT_NE(eligible, std::string::npos);
    EXPECT_LT(eligible, candidates.find("task_reference("));
    EXPECT_NE(candidates.find("continue;", eligible), std::string::npos);
}

TEST(ProcSource, TheWatchedProcessHasItsOwnQuotaAndTheChainIsCountedWithoutIt)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/proc.c");
    const std::string report = switch_ios::test::Body(source, "void switch_proc_report(__unused");
    EXPECT_NE(report.find("round_left = switch_proc_round_lines(watched)"), std::string::npos);
    EXPECT_NE(report.find("quota = switch_proc_thread_quota(chain)"), std::string::npos);
    EXPECT_NE(report.find("switch_proc_quota_in(SWITCH_PROC_WATCH_LINES)"), std::string::npos);
    EXPECT_NE(report.find("switch_proc_extra_cap(chain, quota)"), std::string::npos);
    EXPECT_EQ(report.find("switch_proc_thread_quota(npicks)"), std::string::npos);
}

TEST(ProcSource, ThreadLinesComeBeforeTheExtraLinesOfTheirProcess)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/proc.c");
    const std::string task = switch_ios::test::Body(source, "static void proc_report_task(");
    EXPECT_LT(task.find("proc_report_thread("), task.find("proc_flush_extras("));
    const std::string thread = switch_ios::test::Body(source, "static void proc_report_thread(");
    // the thread's own line is logged by proc_log; the extra lines only wait in the table until the flush
    EXPECT_EQ(thread.find("proc_log(&proc_extras"), std::string::npos);
    EXPECT_NE(thread.find("switch_proc_place_frames("), std::string::npos);
    const std::string flush = switch_ios::test::Body(source, "static void proc_flush_extras(");
    EXPECT_NE(flush.find("switch_proc_extras_written("), std::string::npos);
    EXPECT_NE(flush.find("frame lines not written"), std::string::npos);
}

TEST(ProcSource, DebugOnlyAndNothingHeldAcrossTheSleepingCalls)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/proc.c");
    EXPECT_NE(source.find("#if DEVELOPMENT || DEBUG"), std::string::npos);
    const std::string endif = "#endif /* DEVELOPMENT || DEBUG */";
    ASSERT_TRUE(source.rfind(endif) != std::string::npos);
    EXPECT_EQ(source.find_first_not_of(" \n", source.rfind(endif) + endif.size()), std::string::npos);
    const std::string report = switch_ios::test::Body(source, "static void proc_report_thread(");
    EXPECT_NE(report.find("thread_unlock(t);"), std::string::npos);
    EXPECT_LT(report.find("thread_unlock(t);"), report.find("switch_stall_take_owner("));
    EXPECT_LT(report.find("switch_stall_take_owner("), report.find("switch_stall_put_user("));
    const std::string stall = switch_ios::test::SourceText("../switch/diag/stall.c");
    const std::string tick = switch_ios::test::Body(stall, "void switch_stall_tick(uint64_t now)\n{\n    bool due");
    EXPECT_NE(tick.find("switch_proc_tick(now, event);"), std::string::npos);
    EXPECT_LT(tick.find("simple_unlock(&stall_lock);"), tick.find("switch_proc_tick(now, event);"));
}
