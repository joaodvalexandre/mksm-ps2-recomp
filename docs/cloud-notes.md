# Cloud notes (2026-12-07, branch cloud/2026-12-07-nlg-return2)

Done: task 5 (what calls `_NLG_Return2`). Report: `docs/research/2026-12-07-nlg-return2.md`. Finding (from the code):
no setjmp/longjmp/SEH anywhere; the EE's thread switches are C++ exceptions (`EeDispatcherTransfer`, thrown per
blocking syscall, invoked callback and thread exit, unwinding every recompiled guest frame, returning through
`_NLG_Return2`). The time-slice switch does not throw. One diagnostic, off by default:
`patches/0066-trace-ee-transfers.patch` (`PS2X_TRACE_EE_TRANSFERS=1`), test "EE dispatcher transfers are counted by kind".

Verified by tests (Linux, `scripts/linux-tests.sh`, all patches 0001-0062 + 0066 apply): the three IOP suites pass;
`ps2x_tests` 521/522, the one failure is the known GCC constant-folding artifact ("VU FTOI saturates..."). Inferred
only: throws per frame and the cost per throw. Not run: the game.

Numbering: starts from `vu1-native` (patches up to 0062). Unmerged cloud branches use 0063 (iop-thread-audit), 0064
(heap-jumps), 0065 (iop-interp-bench); 0066 touches only `EeScheduler.cpp`, `ee_scheduler.h` and the kernel test
file, so it applies in any order with them. Tasks 2-4 are done on their own branches but not ticked here.

Left: tasks 6 and 8; and the fix for the exceptions if Windows shows a large cost (see the research note, option 3).

Windows: `scripts\build.cmd -Tests` should pass including "EE dispatcher transfers are counted by kind". To measure:
`set PS2X_TRACE_EE_TRANSFERS=1`, `scripts\run.cmd 60`, then `findstr /c:"[ee-transfer]" logs\run_err.log`: lines
`[ee-transfer] 1.00s: block=<n> reschedule=<n> invoke=<n> exit=<n> caught=<n> mean_unwind_us=<x> total_unwind_ms=<y>`.
`total_unwind_ms` is the exception cost per second (compare with the 12 % = about 120 ms/s on the earlier profile).
Without the variable the game behaves as before.
