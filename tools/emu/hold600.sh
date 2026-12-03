#!/bin/sh
# The next run in one command: the host tests with the cache off (the proc and stall kernel tests, the proc_rounds and
# gui tests), then the kernel build and a 600 s hold on the Erista board, then the wait report on the new run (which
# includes locationd, the Core Location migration threads and the SwitchProc line count). Stops at the first failure. Run from the repository root on the Mac.
set -eu
bazel test //kernel/tests:xnu_proc_test //kernel/tests:xnu_stall_test //tools/emu:proc_rounds_test //tools/emu:gui_test \
  --cache_test_results=no
bazel run //tools/emu:check -- --kind=ios17 --board=erista --until gui --hold 600 --timeout 7200 \
  --bootargs "switch-no-gpu" || echo "check exited $? (a missing milestone is a result, not a failure of this script)"
RUN=$(ls -dt out/emu/ios17-erista-* | head -1)
echo "run: $RUN"
tools/emu/proc_wait_report.sh "$RUN" "${THREADS:-auto}" lsd 190 "${FRAME:-main+0x81e90}"
