// kernel/switch/diag/stall.h, the decisions of XNU's UI stall reports: which samples of SpringBoard's or backboardd's
// main thread are a stall, that a stall is reported once and its end once, how waits and user addresses are named.
#include <gtest/gtest.h>

#include <cstdint>
#include <regex>
#include <string>
#include <vector>

#include "bazel/testing/source_text.h"
#include "xnu_stall_harness.h"

namespace {
constexpr uint64_t kT = 1000;  // the threshold, in ticks

xnu_stall_sample Waiting(uint64_t lastRun, uint64_t now, bool runLoopIdle = false)
{
    xnu_stall_sample s{};
    s.waiting = true;
    s.run_loop_idle = runLoopIdle;
    s.last_run = lastRun;
    s.made_runnable = xnu_stall_not_runnable();
    s.now = now;
    return s;
}

xnu_stall_sample Runnable(uint64_t lastRun, uint64_t madeRunnable, uint64_t now)
{
    xnu_stall_sample s{};
    s.runnable = true;
    s.last_run = lastRun;
    s.made_runnable = madeRunnable;
    s.now = now;
    return s;
}

xnu_stall_sample Running(uint64_t lastRun, uint64_t now)
{
    xnu_stall_sample s{};
    s.running = true;
    s.last_run = lastRun;
    s.made_runnable = xnu_stall_not_runnable();
    s.now = now;
    return s;
}
}  // namespace

TEST(XnuStall, ThresholdIsTwoSeconds)
{
    EXPECT_EQ(xnu_stall_threshold_ns(), 2000000000ull);
}

TEST(XnuStall, WhatIsAStall)
{
    const xnu_stall_sample brief = Waiting(100, 100 + kT - 1);
    EXPECT_EQ(xnu_stall_kind(&brief, kT), 0);
    const xnu_stall_sample blocked = Waiting(100, 100 + kT);
    EXPECT_EQ(xnu_stall_kind(&blocked, kT), 1);
    // An idle run loop (a port set receive) is the main thread at rest, however long.
    const xnu_stall_sample idle = Waiting(100, 100 + 50 * kT, true);
    EXPECT_EQ(xnu_stall_kind(&idle, kT), 0);
    // Runnable counts from when it was made runnable, not from when it left the core.
    const xnu_stall_sample woken = Runnable(100, 100 + 40 * kT, 100 + 40 * kT + kT - 1);
    EXPECT_EQ(xnu_stall_kind(&woken, kT), 0);
    const xnu_stall_sample starved = Runnable(100, 100 + 40 * kT, 100 + 41 * kT);
    EXPECT_EQ(xnu_stall_kind(&starved, kT), 2);
    const xnu_stall_sample unset = Runnable(100, xnu_stall_not_runnable(), 100 + 41 * kT);
    EXPECT_EQ(xnu_stall_kind(&unset, kT), 0);
    const xnu_stall_sample running = Running(100, 100 + 41 * kT);
    EXPECT_EQ(xnu_stall_kind(&running, kT), 0);
    // A clock behind the sample's times (another CPU's stamp) is no stall.
    const xnu_stall_sample behind = Waiting(5000, 4000);
    EXPECT_EQ(xnu_stall_kind(&behind, kT), 0);
}

TEST(XnuStall, OneBeginAndOneEndPerEpisode)
{
    xnu_stall_reset();
    uint64_t now = 100;
    const xnu_stall_sample early = Waiting(100, now += kT / 2);
    EXPECT_EQ(xnu_stall_step(&early, kT), 0);
    const xnu_stall_sample begun = Waiting(100, now += kT);
    EXPECT_EQ(xnu_stall_step(&begun, kT), 1);
    EXPECT_EQ(xnu_stall_since(), 100u);
    EXPECT_EQ(xnu_stall_episode_kind(), 1);
    for (int i = 0; i < 100; ++i) {
        const xnu_stall_sample still = Waiting(100, now += kT);
        EXPECT_EQ(xnu_stall_step(&still, kT), 0) << "reported once however long it lasts";
    }
    // Woken but not run yet: the same episode.
    const xnu_stall_sample woken = Runnable(100, now, now + 1);
    EXPECT_EQ(xnu_stall_step(&woken, kT), 0);
    const xnu_stall_sample ran = Running(100, now += 2);
    EXPECT_EQ(xnu_stall_step(&ran, kT), 2);
    // Running again, or blocked again for less than the threshold: nothing.
    const xnu_stall_sample again = Running(100, now += 2);
    EXPECT_EQ(xnu_stall_step(&again, kT), 0);
    const uint64_t left = now += 5;
    const xnu_stall_sample brief = Waiting(left, left + kT / 2);
    EXPECT_EQ(xnu_stall_step(&brief, kT), 0);
    // A new stall is a new episode.
    const xnu_stall_sample second = Waiting(left, left + 3 * kT);
    EXPECT_EQ(xnu_stall_step(&second, kT), 1);
    EXPECT_EQ(xnu_stall_since(), left);
    // An end seen through a new last_run_time (it ran between two samples and blocked again).
    const xnu_stall_sample next = Waiting(left + 4 * kT, left + 4 * kT + 1);
    EXPECT_EQ(xnu_stall_step(&next, kT), 2);
}

TEST(XnuStall, StarvationIsReportedFromWhenItWasMadeRunnable)
{
    xnu_stall_reset();
    const xnu_stall_sample idle = Waiting(100, 100 + 30 * kT, true);
    EXPECT_EQ(xnu_stall_step(&idle, kT), 0);
    const xnu_stall_sample starved = Runnable(100, 100 + 30 * kT, 100 + 32 * kT);
    EXPECT_EQ(xnu_stall_step(&starved, kT), 1);
    EXPECT_EQ(xnu_stall_since(), 100 + 30 * kT);
    EXPECT_EQ(xnu_stall_episode_kind(), 2);
}

// The names follow block_hint.h's thread_snapshot_wait_flags by value.
TEST(XnuStall, WaitNamesFollowBlockHint)
{
    const std::string hints = switch_ios::test::SourceText("../xnu-10063.141.1/osfmk/kern/block_hint.h");
    const std::regex entry("(kThreadWait[A-Za-z]+) += 0x([0-9a-f]+),");
    unsigned count = 0;
    for (std::sregex_iterator it(hints.begin(), hints.end(), entry), end; it != end; ++it) {
        const unsigned value = (unsigned)std::stoul((*it)[2].str(), nullptr, 16);
        EXPECT_EQ(value, count) << (*it)[1].str() << ": the table is indexed by value";
        ++count;
    }
    EXPECT_EQ(count, xnu_stall_wait_names());
    EXPECT_STREQ(xnu_stall_wait_name(0x02), "mach_msg receive");
    EXPECT_STREQ(xnu_stall_wait_name(0x03), "mach_msg receive on a port set");
    EXPECT_STREQ(xnu_stall_wait_name(0x04), "mach_msg send");
    EXPECT_STREQ(xnu_stall_wait_name(0x0a), "ulock");
    EXPECT_STREQ(xnu_stall_wait_name(0x10), "workloop sync wait");
    EXPECT_STREQ(xnu_stall_wait_name(0x14), "compressor");
    EXPECT_STREQ(xnu_stall_wait_name(0x15), "unknown wait");
}

TEST(XnuStall, UserAddresses)
{
    uint64_t value = 0;
    // Shared cache: unslid.
    EXPECT_EQ(xnu_stall_user_where(0x1a0001234, 0x180000000, 0x40000000, 0x8000000, 0x100000000, &value), 1);
    EXPECT_EQ(value, 0x198001234u);
    // Main executable: offset from its Mach-O header.
    EXPECT_EQ(xnu_stall_user_where(0x100004321, 0x180000000, 0x40000000, 0x8000000, 0x100000000, &value), 2);
    EXPECT_EQ(value, 0x4321u);
    // Anything else as it is.
    EXPECT_EQ(xnu_stall_user_where(0x2800001000, 0x180000000, 0x40000000, 0x8000000, 0x100000000, &value), 0);
    EXPECT_EQ(value, 0x2800001000u);
    // No shared region.
    EXPECT_EQ(xnu_stall_user_where(0x1a0001234, 0, 0, 0, 0, &value), 0);
}

// The end of a stall names the threads that ran the most since its first line: their gains over the snapshot, most
// first, a thread born since counting whole; a cut-short snapshot counts nothing for a thread it may have missed.
TEST(XnuStall, MostRunSinceTheFirstLine)
{
    const uint64_t tids[] = {0x47c, 0x17cd, 0x25a, 0x17d8, 0x2b3};
    const uint64_t cpus[] = {9000, 100, 50000, 200, 7000};
    const uint64_t nowTids[] = {0x25a, 0x17d8, 0x2b3, 0x47c, 0x17cd, 0x2b2};
    const uint64_t nowCpus[] = {50010, 2400, 9500, 9700, 3100, 1800};
    uint64_t top[4] = {}, gains[4] = {};
    EXPECT_EQ(xnu_stall_most(tids, cpus, 5, true, nowTids, nowCpus, 6, 4, top, gains), 4u);
    EXPECT_EQ(top[0], 0x17cdu);
    EXPECT_EQ(gains[0], 3000u);
    EXPECT_EQ(top[1], 0x2b3u);
    EXPECT_EQ(gains[1], 2500u);
    EXPECT_EQ(top[2], 0x17d8u);
    EXPECT_EQ(gains[2], 2200u);
    EXPECT_EQ(top[3], 0x2b2u);
    EXPECT_EQ(gains[3], 1800u);

    EXPECT_EQ(xnu_stall_most(tids, cpus, 5, false, nowTids, nowCpus, 6, 4, top, gains), 4u);
    EXPECT_EQ(top[3], 0x47cu);
    EXPECT_EQ(gains[3], 700u);

    const uint64_t idle[] = {50000, 200, 7000, 9000, 100};
    const uint64_t idleTids[] = {0x25a, 0x17d8, 0x2b3, 0x47c, 0x17cd};
    EXPECT_EQ(xnu_stall_most(tids, cpus, 5, true, idleTids, idle, 5, 4, top, gains), 0u);
    EXPECT_EQ(top[0], 0u);
}

TEST(XnuStall, IdleRunLoopLineIsOncePerParkThenEveryRepeat)
{
    constexpr uint64_t kAfter = 10, kRepeat = 20;
    xnu_stall_idle_reset();
    EXPECT_EQ(xnu_stall_idle_ns(), 10000000000ull);
    EXPECT_EQ(xnu_stall_idle_repeat_ns(), 20000000000ull);
    const xnu_stall_sample early = Waiting(100, 100 + kAfter - 1, true);
    EXPECT_EQ(xnu_stall_idle_due(&early, kAfter, kRepeat), 0);
    const xnu_stall_sample first = Waiting(100, 100 + kAfter, true);
    EXPECT_EQ(xnu_stall_idle_due(&first, kAfter, kRepeat), 1);
    const xnu_stall_sample again = Waiting(100, 100 + kAfter + kRepeat - 1, true);
    EXPECT_EQ(xnu_stall_idle_due(&again, kAfter, kRepeat), 0);
    const xnu_stall_sample second = Waiting(100, 100 + kAfter + kRepeat, true);
    EXPECT_EQ(xnu_stall_idle_due(&second, kAfter, kRepeat), 1);
}

TEST(XnuStall, IdleRunLoopLineStartsOverWhenTheThreadRanInBetween)
{
    constexpr uint64_t kAfter = 10, kRepeat = 20;
    xnu_stall_idle_reset();
    const xnu_stall_sample first = Waiting(100, 120, true);
    EXPECT_EQ(xnu_stall_idle_due(&first, kAfter, kRepeat), 1);
    // A new park (last_run moved) is a new line as soon as it is long enough, however recent the last one was.
    const xnu_stall_sample next = Waiting(125, 136, true);
    EXPECT_EQ(xnu_stall_idle_due(&next, kAfter, kRepeat), 1);
}

TEST(XnuStall, IdleRunLoopLineIgnoresOtherWaitsAndRunningThreads)
{
    constexpr uint64_t kAfter = 10, kRepeat = 20;
    xnu_stall_idle_reset();
    const xnu_stall_sample blocked = Waiting(100, 500, false);  // a stall, not an idle run loop
    EXPECT_EQ(xnu_stall_idle_due(&blocked, kAfter, kRepeat), 0);
    const xnu_stall_sample running = Running(100, 500);
    EXPECT_EQ(xnu_stall_idle_due(&running, kAfter, kRepeat), 0);
    const xnu_stall_sample future = Waiting(600, 500, true);  // a clock that stepped back
    EXPECT_EQ(xnu_stall_idle_due(&future, kAfter, kRepeat), 0);
}

TEST(XnuStall, TheOwnerChainStopsAtACycleAndAtItsDepth)
{
    const unsigned hops = xnu_stall_chain_hops();
    EXPECT_EQ(hops, 4u);
    uint64_t visited[16] = {0x10e, 0x24a};  // the waiter, then its first owner
    EXPECT_EQ(xnu_stall_chain_check(visited, 2, 0x31), 0);
    EXPECT_EQ(xnu_stall_chain_check(visited, 2, 0x10e), 1);  // back to the waiter
    EXPECT_EQ(xnu_stall_chain_check(visited, 2, 0x24a), 1);  // its owner owns itself
    visited[2] = 0x31;
    EXPECT_EQ(xnu_stall_chain_check(visited, 3, 0x31), 1);  // back to a middle hop
    // Room for the waiter, the first owner and `hops` more: the last of them is still followed, one more is not.
    EXPECT_EQ(xnu_stall_chain_check(visited, hops + 1, 0x99), 0);
    EXPECT_EQ(xnu_stall_chain_check(visited, hops + 2, 0x99), 2);
    visited[hops + 1] = 0x77;
    EXPECT_EQ(xnu_stall_chain_check(visited, hops + 2, 0x77), 1);  // a cycle is named as one even at the limit
}

namespace {
// n frames at 0x1000 + 0x40 * i, each pointing at the next; the last one's next is `last`.
std::vector<xnu_stall_record> Chain(unsigned n, uint64_t last = 0)
{
    std::vector<xnu_stall_record> m;
    for (unsigned i = 0; i < n; i++) {
        const uint64_t addr = 0x1000 + 0x40ull * i;
        m.push_back({addr, i + 1 < n ? addr + 0x40 : last, 0x180000000ull + i});
    }
    return m;
}

struct Walked {
    std::vector<uint64_t> rets;
    int end;
};

Walked Walk(const std::vector<xnu_stall_record> &m, uint64_t fp, unsigned max)
{
    uint64_t rets[64] = {0};
    Walked w{};
    const unsigned n = xnu_stall_walk(m.data(), (unsigned)m.size(), fp, max, rets, &w.end);
    w.rets.assign(rets, rets + n);
    return w;
}
}  // namespace

// kMore stops at the caller's bound, kTop is a chain that ends the way every thread's does.
constexpr int kMore = 0, kTop = 1, kNoReturn = 2, kUnaligned = 3, kOutside = 4, kUnreadable = 5, kBackwards = 6,
              kFar = 7;

TEST(XnuStall, TheFrameWalkFollowsAChainAndStopsAtTheCallersBound)
{
    const auto m = Chain(30);
    const Walked first = Walk(m, 0x1000, 8);
    ASSERT_EQ(first.rets.size(), 8u);
    EXPECT_EQ(first.end, kMore);
    EXPECT_EQ(first.rets[0], 0x180000000u);
    EXPECT_EQ(first.rets[7], 0x180000007u);
    // A second walk over the same chain reaches the 24th frame and no further.
    const Walked all = Walk(m, 0x1000, 24);
    ASSERT_EQ(all.rets.size(), 24u);
    EXPECT_EQ(all.rets[23], 0x180000017u);
    EXPECT_EQ(all.end, kMore);
    EXPECT_EQ(std::vector<uint64_t>(all.rets.begin(), all.rets.begin() + 8), first.rets);
}

TEST(XnuStall, TheFrameWalkEndsAChainThatEndsAndSaysHow)
{
    const Walked top = Walk(Chain(5), 0x1000, 24);
    EXPECT_EQ(top.rets.size(), 5u);
    EXPECT_EQ(top.end, kTop);  // the last record's next pointer is 0
    EXPECT_FALSE(xnu_stall_walk_odd(top.end));

    auto m = Chain(3);
    m[2].ret = 0;  // no return address: not printed
    const Walked noret = Walk(m, 0x1000, 24);
    EXPECT_EQ(noret.rets.size(), 2u);
    EXPECT_EQ(noret.end, kNoReturn);
    EXPECT_FALSE(xnu_stall_walk_odd(noret.end));

    EXPECT_EQ(Walk(Chain(3), 0, 24).end, kTop);  // no frame pointer at all
    EXPECT_EQ(Walk(Chain(3), 0, 24).rets.size(), 0u);
}

TEST(XnuStall, TheFrameWalkDoesNotTrustAnAbnormalChain)
{
    // Not aligned: nothing is read.
    EXPECT_EQ(Walk(Chain(3), 0x1004, 24).end, kUnaligned);
    EXPECT_EQ(Walk(Chain(3), 0x1004, 24).rets.size(), 0u);
    // Outside user space (a kernel or signed pointer), at the start and further on.
    EXPECT_EQ(Walk(Chain(3), 1ull << 48, 24).end, kOutside);
    EXPECT_EQ(Walk(Chain(3), 0xffffff8000001000ull, 24).end, kOutside);
    // ... and one step below the limit, where the next frame pointer is the first one outside.
    const uint64_t edge = (1ull << 48) - 0x40;
    std::vector<xnu_stall_record> top = {{edge, 1ull << 48, 0xaa}};
    const Walked out = Walk(top, edge, 24);
    EXPECT_EQ(out.rets.size(), 1u);
    EXPECT_EQ(out.end, kOutside);
    // A kernel-looking next pointer is a jump, which ends the walk too.
    EXPECT_EQ(Walk(Chain(3, 0xfff0000000001000ull), 0x1000, 24).end, kFar);
    // Unreadable: the first record, then one further on (the ones before it still print).
    EXPECT_EQ(Walk(Chain(3), 0x2000, 24).end, kUnreadable);
    auto gap = Chain(3);
    gap[1].next = 0x9000;
    const Walked cut = Walk(gap, 0x1000, 24);
    EXPECT_EQ(cut.rets.size(), 2u);
    EXPECT_EQ(cut.end, kUnreadable);
    EXPECT_TRUE(xnu_stall_walk_odd(cut.end));
}

TEST(XnuStall, TheFrameWalkCannotLoopOrJump)
{
    // A record that points at itself, and two that point at each other: the bound is not what stops them.
    std::vector<xnu_stall_record> self = {{0x1000, 0x1000, 0xaa}};
    const Walked a = Walk(self, 0x1000, 64);
    EXPECT_EQ(a.rets.size(), 1u);
    EXPECT_EQ(a.end, kBackwards);
    std::vector<xnu_stall_record> pair = {{0x1000, 0x1040, 0xaa}, {0x1040, 0x1000, 0xbb}};
    const Walked b = Walk(pair, 0x1000, 64);
    EXPECT_EQ(b.rets.size(), 2u);
    EXPECT_EQ(b.end, kBackwards);
    EXPECT_TRUE(xnu_stall_walk_odd(b.end));
    // Up is only as far as one stack: 16 MiB is the most, one byte more (aligned: 8) is not followed.
    std::vector<xnu_stall_record> jump = {{0x1000, 0x1000 + (16ull << 20), 0xaa}, {0x1000 + (16ull << 20), 0, 0xbb}};
    EXPECT_EQ(Walk(jump, 0x1000, 24).end, kTop);
    jump[0].next += 8;
    jump[1].addr += 8;
    const Walked far = Walk(jump, 0x1000, 24);
    EXPECT_EQ(far.rets.size(), 1u);
    EXPECT_EQ(far.end, kFar);
}

TEST(XnuStall, TheFrameWalkStaysEndedAndNamesEveryEnd)
{
    uint64_t rets[4];
    int end = 0;
    const auto m = Chain(1);
    EXPECT_EQ(xnu_stall_walk(m.data(), 1, 0x1000, 4, rets, &end), 1u);
    EXPECT_EQ(end, kTop);
    EXPECT_STREQ(xnu_stall_walk_end_name(kMore), "the bound");
    EXPECT_STREQ(xnu_stall_walk_end_name(kTop), "the outermost frame");
    EXPECT_STREQ(xnu_stall_walk_end_name(kNoReturn), "a return address of 0");
    EXPECT_STREQ(xnu_stall_walk_end_name(kUnaligned), "an unaligned frame pointer");
    EXPECT_STREQ(xnu_stall_walk_end_name(kOutside), "a frame pointer outside user space");
    EXPECT_STREQ(xnu_stall_walk_end_name(kUnreadable), "an unreadable frame");
    EXPECT_STREQ(xnu_stall_walk_end_name(kBackwards), "a frame pointer not above the last (a loop)");
    EXPECT_STREQ(xnu_stall_walk_end_name(kFar), "a frame pointer too far above the last");
    EXPECT_STREQ(xnu_stall_walk_end_name(99), "an unknown end");
    EXPECT_FALSE(xnu_stall_walk_odd(kMore));
}

// The first line of a stall keeps what it printed before the walk was shared, for chains that are not abnormal.
TEST(XnuStall, TheFirstEightFramesAreWhatTheOldLoopPrinted)
{
    std::vector<std::vector<xnu_stall_record>> chains = {Chain(30), Chain(8), Chain(3), Chain(1), {}};
    auto noret = Chain(5);
    noret[3].ret = 0;
    chains.push_back(noret);
    std::vector<xnu_stall_record> loop = {{0x1000, 0x1000, 0xaa}};
    chains.push_back(loop);
    for (const auto &m : chains) {
        for (uint64_t fp : {0x1000ull, 0x1004ull, 0ull, 0x5000ull}) {
            uint64_t want[8] = {0}, got[8] = {0};
            int end = 0;
            const unsigned a = xnu_stall_walk_reference(m.data(), (unsigned)m.size(), fp, 8, want);
            const unsigned b = xnu_stall_walk(m.data(), (unsigned)m.size(), fp, 8, got, &end);
            ASSERT_EQ(a, b);
            for (unsigned i = 0; i < a; i++) {
                EXPECT_EQ(want[i], got[i]);
            }
        }
    }
}

TEST(XnuStall, EverySyncLinkStateHasItsName)
{
    EXPECT_STREQ(xnu_stall_sync_link_name(0), "ANY");
    EXPECT_STREQ(xnu_stall_sync_link_name(1), "PORT");
    EXPECT_STREQ(xnu_stall_sync_link_name(2), "WORKLOOP_KNOTE");
    EXPECT_STREQ(xnu_stall_sync_link_name(3), "WORKLOOP_STASH");
    EXPECT_STREQ(xnu_stall_sync_link_name(4), "NO_LINKAGE");
    EXPECT_STREQ(xnu_stall_sync_link_name(5), "RCV_THREAD");
    // The field is three bits wide: 6 and 7 are not states, nor is anything else.
    EXPECT_STREQ(xnu_stall_sync_link_name(6), "unknown");
    EXPECT_STREQ(xnu_stall_sync_link_name(7), "unknown");
    EXPECT_STREQ(xnu_stall_sync_link_name(0xffffffffu), "unknown");
}

// The names are the suffixes of ipc_port.h's PORT_SYNC_LINK_* in both trees, by value and with none missing.
TEST(XnuStall, SyncLinkNamesFollowTheIpcPortHeaderOfBothTrees)
{
    for (const char *path : {"../xnu-10063.141.1/osfmk/ipc/ipc_port.h", "../xnu-12377.121.6/osfmk/ipc/ipc_port.h"}) {
        const std::string header = switch_ios::test::SourceText(path);
        const std::regex entry("#define PORT_SYNC_LINK_([A-Z_]+) +\\((0x)?([0-9a-f]+)\\)");
        unsigned count = 0;
        for (std::sregex_iterator it(header.begin(), header.end(), entry), end; it != end; ++it) {
            const unsigned base = (*it)[2].matched ? 16 : 10;
            const unsigned value = (unsigned)std::stoul((*it)[3].str(), nullptr, base);
            EXPECT_EQ(std::string(xnu_stall_sync_link_name(value)), (*it)[1].str()) << path;
            ++count;
        }
        EXPECT_EQ(count, 6u) << path << ": a state was added or removed, and the names with it";
        for (const char *name : {"ip_srp_msg_sent", "ip_srp_lost_link", "ip_in_transit", "ip_in_limbo",
                                 "ip_get_destination", "ip_get_receiver"}) {
            EXPECT_NE(header.find(name), std::string::npos) << path << " no longer has " << name;
        }
    }
}

TEST(XnuStall, AReceiveRightIsNamedByWhereThePortSaysItIs)
{
    //                                          active in_space transit limbo kernel reply task
    EXPECT_EQ(xnu_stall_receiver_kind(false, true, false, false, false, false, true), 1);   // dead beats the rest
    EXPECT_EQ(xnu_stall_receiver_kind(true, true, false, false, false, false, true), 0);    // a task
    EXPECT_EQ(xnu_stall_receiver_kind(true, true, false, false, true, false, false), 4);    // the kernel's space
    EXPECT_EQ(xnu_stall_receiver_kind(true, true, false, false, false, true, false), 5);    // the reply space
    EXPECT_EQ(xnu_stall_receiver_kind(true, true, false, false, false, false, false), 6);   // a space, no task
    EXPECT_EQ(xnu_stall_receiver_kind(true, false, true, false, false, false, false), 2);   // in transit
    EXPECT_EQ(xnu_stall_receiver_kind(true, false, false, true, false, false, false), 3);   // in limbo
    EXPECT_EQ(xnu_stall_receiver_kind(true, false, false, false, false, false, false), 7);  // none of them
    EXPECT_EQ(xnu_stall_receiver_kind(true, true, true, true, false, false, true), 0);      // a space wins over stale flags
    EXPECT_STREQ(xnu_stall_receiver_name(1), "the port is dead");
    EXPECT_STREQ(xnu_stall_receiver_name(2), "its receive right is in transit (in a message queued at another port)");
    EXPECT_STREQ(xnu_stall_receiver_name(3), "its receive right is in limbo (held by no space and no message)");
    EXPECT_STREQ(xnu_stall_receiver_name(4), "its receive right is in the kernel's space");
    EXPECT_STREQ(xnu_stall_receiver_name(5), "its receive right is in the reply space");
    EXPECT_STREQ(xnu_stall_receiver_name(6), "its receive right is in a space with no task");
    EXPECT_STREQ(xnu_stall_receiver_name(7), "its receive right is in no state the port names");
    EXPECT_STREQ(xnu_stall_receiver_name(0), "its receive right is held by a task");
}

// A line that does not fit ends in the mark, and nothing after it is written; one that fits is not touched.
TEST(XnuStall, ClipMarksACutLine)
{
    char buf[32];
    bool cut = false;
    unsigned at = xnu_stall_clip(buf, sizeof(buf), 0, "short", &cut);
    EXPECT_FALSE(cut);
    EXPECT_EQ(at, 5u);
    EXPECT_STREQ(buf, "short");
    at = xnu_stall_clip(buf, sizeof(buf), at, "0123456789012345678901234567890123456789", &cut);
    EXPECT_TRUE(cut);
    EXPECT_EQ(at, sizeof(buf));
    EXPECT_EQ(std::string(buf), std::string("short0123456789012345678901") .substr(0, 25) + " [cut]");
}

TEST(XnuStall, ClipFitsExactlyUpToTheLastCharacter)
{
    char buf[16];
    bool cut = true;
    const unsigned at = xnu_stall_clip(buf, sizeof(buf), 0, "123456789012345", &cut);  // 15 characters and the NUL
    EXPECT_FALSE(cut);
    EXPECT_EQ(at, 15u);
    xnu_stall_clip(buf, sizeof(buf), 0, "1234567890123456", &cut);  // one more
    EXPECT_TRUE(cut);
    EXPECT_EQ(std::string(buf), std::string("123456789") + " [cut]");
}

TEST(XnuStall, ClipTreatsAFormattingErrorAsACutLine)
{
    char buf[16] = {};
    EXPECT_EQ(xnu_stall_clip_wrote(buf, sizeof(buf), 3, -1), sizeof(buf));
    EXPECT_EQ(std::string(buf + 9), " [cut]");
}

TEST(XnuStall, SourceEveryLinePutGoesThroughTheClip)
{
    const std::string source = switch_ios::test::SourceText("../switch/diag/stall_snapshot.c");
    const std::string put = switch_ios::test::Body(source, "void switch_stall_put(struct stall_line *l, const char *fmt, ...)\n{");
    EXPECT_NE(put.find("switch_stall_clip("), std::string::npos);
}
