// kernel/switch/diag/save.c and its neighbours as text: the three gates, no panic, no I/O in a hook or under a lock, the writer's
// phases and priority, the leaf lock count, the kern_exec.c call and the card and display exports (xnu_save_test.cpp has the
// decisions).
#include <gtest/gtest.h>

#include <string>

#include "bazel/testing/source_text.h"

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
    EXPECT_LT(exec.find("save_gate()"), exec.find("thread_call_allocate_with_qos"));
    EXPECT_LT(exec.find("thread_call_allocate_with_qos"), exec.find("os_atomic_store(&save_enabled, 1"));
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
    EXPECT_EQ(locks, 5u) << "the stall note, the proc note, the look, and the writer's two";
    EXPECT_NE(save.find("thread_call_allocate_with_qos(save_writer, NULL, THREAD_QOS_USER_INITIATED, THREAD_CALL_OPTIONS_ONCE)"),
              std::string::npos);
    EXPECT_EQ(save.find("THREAD_CALL_PRIORITY_LOW,"), std::string::npos) << "priority 4 waits up to 250 ms per wake up";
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

TEST(SaveSource, TheProcNoteTakesOnlyTheLeafLockAndSchedulerInternalsStayInTheirOwnFile)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    const std::string note = switch_ios::test::Body(save, "void switch_save_proc_note(");
    EXPECT_NE(note.find("save_enabled"), std::string::npos);
    EXPECT_NE(note.find("lck_spin_lock(&save_lock);"), std::string::npos);
    EXPECT_NE(note.find("switch_save_proc_put("), std::string::npos);
    EXPECT_EQ(save.find("runnable_timer"), std::string::npos);
    const std::string sched = switch_ios::test::SourceText("../switch/diag/save_sched.c");
    EXPECT_NE(sched.find("#if DEVELOPMENT || DEBUG"), std::string::npos);
    EXPECT_NE(sched.find("timer_grab(&self->runnable_timer)"), std::string::npos);
    const std::string objects = switch_ios::test::SourceText("../switch/objects.bzl");
    EXPECT_NE(objects.find("(\"osfmk/kern/sched_prim.c\", \"diag/save_sched.c\", [])"), std::string::npos);
    const std::string proc = switch_ios::test::SourceText("../switch/diag/proc.c");
    const std::string report = switch_ios::test::Body(proc, "static void proc_report_task(");
    EXPECT_NE(report.find("switch_save_proc_note(process, tg->pid, cpu_ns / 1000000ull, d.known,"), std::string::npos);
    EXPECT_LT(report.find("switch_task_name(tg->task, process"), report.find("switch_save_proc_note("));
}

TEST(SaveSource, TheWriterTimesEachPhaseAndTheWaitFromTheLooksAsk)
{
    const std::string save = switch_ios::test::SourceText("../switch/diag/save.c");
    const std::string io = switch_ios::test::Body(save, "static unsigned int save_io(");
    for (const char *needle : {"phases->open_us", "phases->write_us", "phases->fsync_us", "phases->close_us"})
        EXPECT_NE(io.find(needle), std::string::npos) << needle;
    EXPECT_LT(io.find("VNOP_FSYNC"), io.find("phases->fsync_us"));
    EXPECT_LT(io.find("phases->fsync_us"), io.find("vnode_close"));
    const std::string writer = switch_ios::test::Body(save, "static void save_writer(__unused");
    EXPECT_LT(writer.find("os_atomic_xchg(&save_enter_us, 0, relaxed)"), writer.find("save_io("));
    EXPECT_NE(writer.find("switch_save_thread_times(&cpu0, &runnable0);"), std::string::npos);
    EXPECT_NE(writer.find("switch_save_phases_note(&save_state, &phases);"), std::string::npos);
    const std::string look = switch_ios::test::Body(save, "void switch_save_look(");
    EXPECT_NE(look.find("os_atomic_load(&save_io_since_ms, relaxed) == 0"), std::string::npos)
        << "an ask made during I/O would charge the whole I/O to the wait";
    EXPECT_LT(look.find("save_enter_us"), look.find("thread_call_enter(save_call);"));
}

TEST(SaveSource, TheCardAndTheDisplayExportOnlyPlainReadsInDebugKernels)
{
    const std::string card = switch_ios::test::SourceText("../../drivers/NativeSwitchBlock/NativeSwitchBlock.cpp");
    const std::string guard = "#if DEVELOPMENT || DEBUG\nextern \"C\" bool switch_sd_status(";
    EXPECT_NE(card.find(guard), std::string::npos);
    const std::string status = switch_ios::test::Between(card, "void statusStats(", "\n    }\n");
    EXPECT_EQ(status.find("lock"), std::string::npos);
    EXPECT_EQ(status.find("readl"), std::string::npos);
    const std::string display = switch_ios::test::SourceText("../../drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp");
    const std::string snapshot = switch_ios::test::Between(display, "void statusSnapshot(", "\n    }\n");
    EXPECT_NE(snapshot.find("out->frame_end_why = (vsyncArmed ? 1u : 0u)"), std::string::npos);
    EXPECT_EQ(snapshot.find("frameEndNeeded()"), std::string::npos) << "the plain members, no call from another thread";
}
