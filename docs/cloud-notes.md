# Cloud notes (2026-12-07, branch cloud/2026-12-07-iop-thread-audit)

Done: task 2 (thread-safety review of the IOP thread, patch 0062). Report: `docs/research/2026-12-07-iop-thread-audit.md`.
One clear race fixed: `patches/0063-rpc-pool-index-atomic.patch` (RPC descriptor pool indices now `std::atomic`), test
"IOP handles from two threads never share a pool slot" in `ps2_sif_dma_tests.cpp`.

Verified by tests (Linux, `scripts/linux-tests.sh`): the three IOP suites pass; `ps2x_tests` 521/522, the one failure is the
known GCC constant-folding artifact in "VU FTOI saturates...". The new test passes with the fix; I did not run it without
the fix, so it is a regression guard, not a proven reproducer. Inferred only: lock order, liveness remark, torn read.
Not done: ThreadSanitizer run (the build was not repeated with `-fsanitize=thread`).

Left: tasks 3-6 and 8 in `docs/CLOUD_TASKS.md`. Optional follow-ups from the audit: try/catch in `iopThreadLoop`; make
`m_mostRecentSampleKey` atomic.

Windows: `scripts\build.cmd -Tests` should report all tests passing, including the new one. In the game nothing visible
should change; a run of the usual sound check (`MKSM_TRACE_AUDIO=1`) should still show no gaps. Safe to merge.
# Cloud notes (2026-12-07, branch cloud/2026-12-07-heap-jumps)

Done: task 3 (jumps into the heap at area changes). Report: `docs/research/2026-12-07-heap-jumps.md` (what is certain
from the code, what is inferred, five candidates ranked). No fix: the cause is not in the runtime as far as the code
shows (most likely the game's own stale pointer, or an IOP/handler timing difference). One diagnostic, off by default:
`patches/0064-trace-guest-writes.patch` (`PS2X_TRACE_GUEST_WRITES=1`), tests `PS2GuestTrace`.

Verified by tests (Linux, `scripts/linux-tests.sh`): three IOP suites pass; `ps2x_tests` 524/525, the one failure is the
known GCC constant-folding artifact in "VU FTOI saturates...". Inferred only: every statement about the game and the
ranking. Not run: the game.

Numbering: this branch starts from `vu1-native`, which does not have `patches/0063` (the atomic RPC pool indices, on
`cloud/2026-12-07-iop-thread-audit`, not merged when this ran). 0064 is independent of it (no shared files except the
test list); both apply in either order, so merge both.

Left: tasks 4, 5, 6, 8 in `docs/CLOUD_TASKS.md` (task 2 is done on its own branch, unmerged: tick it when merging).

Windows: `scripts\build.cmd -Tests` should pass including "PS2GuestTrace". To use it on a heap jump: run with
`PS2X_TRACE_GUEST_WRITES=1` (plus `MKSM_TRACE_ROOM=1`); when the jump happens `logs\run_err.log` has
`[guest-branch:missing-target] ...` followed by `[guest-trace] target|a0|s0|v0|v1 #<seq> t<thread> iop-write|iop-zero|malloc|free 0x<addr>+0x<size>` lines and
`[guest-trace] last ...` lines. How to read them is in section 5 of the research note. Also send the full
`missing-target` line (it holds `trace=`, the last dispatched PCs). Without the toggle nothing changes in the game.
# Cloud notes (2026-12-07, branch cloud/2026-12-07-iop-interp-bench)

Done: task 4 (faster IOP interpreter), small. `patches/0065-iop-bench-single-fetch.patch`: a benchmark + behaviour guard in
`ps2_iop_emulator_tests` and the instruction word fetched once per step (+6 % on the loop: 86.5 -> 92.2 M instr/s on Linux).
Verified by tests (Linux, `scripts/linux-tests.sh` recipe): IOP emulator, import, SPU2 suites pass; `ps2x_tests` 520/521, the one
failure is the known GCC constant-folding artifact ("VU FTOI saturates..."). Inferred only: the real-game benefit.

Numbering: `vu1-native` has patches up to 0062. The unmerged branches `cloud/2026-12-07-iop-thread-audit` (0063) and
`cloud/2026-12-07-heap-jumps` (0064) use the next numbers, so this one is 0065; all three are independent (0065 touches
only the IOP interpreter files and its test file, 0063 the RPC pool in ps2xRuntime/ps2xTest). Tasks 2 and 3 are done on
those branches but not ticked on `vu1-native`: tick them when merging.

Left: tasks 5, 6, 8 in `docs/CLOUD_TASKS.md`; a deeper interpreter speed-up (decoded-instruction cache).

Windows: `scripts\build.cmd -Tests` should pass, including the benchmark guard (no failure line from `ps2_iop_emulator_tests`).
To see numbers: set `PS2X_IOP_BENCH=50` and run `ps2_iop_emulator_tests.exe`; look for `IOP bench: 50000000 instructions in ... M instructions/s`
(the accumulator must read 0x67f2555a at 50 M cycles; at the default 2 M it is 0x55f87f27, which the test checks). In the game
nothing should change; the usual sound check (`MKSM_TRACE_AUDIO=1`) should still show no gaps.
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
# Cloud notes (2026-12-07, branch cloud/2026-12-07-discord-rpc)

Done: task 6 (Discord Rich Presence, first step). `patches/0067-discord-rpc-client.patch` (header-only client
`runtime/ps2_discord_rpc.h` + tests `PS2DiscordRpc`) and `src/z_discord_presence.cpp` (starts it when
`MKSM_DISCORD_APP_ID` is set). Off by default.

Verified by tests (Linux, `scripts/linux-tests.sh`): framing, JSON, a full conversation with a fake Discord over a
unix socket, silence without Discord, prompt stop. Inferred only: the Windows named-pipe transport (never compiled
here), Discord's acceptance of the JSON.

Numbering: starts from `vu1-native` (patches up to 0062). Unmerged cloud branches use 0063 (iop-thread-audit), 0064
(heap-jumps), 0065 (iop-interp-bench), 0066 (nlg-return2); 0067 touches only new files, `ps2xTest/CMakeLists.txt` and
`ps2xTest/src/main.cpp` (one line each, in the test list), so a merge may need a trivial conflict fix there. Tasks 2-5
are done on their own branches but not ticked on `vu1-native`.

Left: tasks 8; the room/area/fighter/mode presence (needs the room manager, see docs/QOL.md); the settings switch.

Windows: `scripts\build.cmd -Tests` should pass including "PS2DiscordRpc" (on Windows the fake-Discord cases are
compiled out; only framing and JSON run). To try it: create a Discord application, then with Discord open
`set MKSM_DISCORD_APP_ID=<id>` (optionally `set MKSM_DISCORD_LARGE_IMAGE=<asset key>`) and `scripts\run.cmd 60`: the
Discord profile shows "Playing Mortal Kombat: Shaolin Monks" with the elapsed time. Without the variable, or with
Discord closed, nothing changes and the game logs nothing. If the pipe code fails to compile, that is the unchecked part.
# Cloud notes (2026-12-07, branch cloud/2026-12-07-ftoi-test-volatile)

Done: part of task 8. `patches/0068-ftoi-test-volatile-inputs.patch` makes the "VU FTOI saturates..." test use volatile
inputs, which removes the only Linux failure (GCC constant folding). Test code only; nothing in the game changes.

Verified (Linux, `scripts/linux-tests.sh`, all patches up to 0062 plus 0068): three IOP suites pass, `ps2x_tests` 521/521.
Inferred only: that the Windows result is unchanged (volatile inputs give the same values on MSVC).

Left: tasks 2-6 are done on their own unmerged branches (patches 0063-0067, see their notes; tick them when merging).
0068 is independent of them (same test file as no other branch). Remaining task 8 leftovers need the game.

Windows: `scripts\build.cmd -Tests` should report all tests passing. No game check needed.
# Cloud notes (2026-12-07, branch cloud/2026-12-07-cleanups-review)

Done: review of task 8 (small cleanups). Result: nothing left that can be done or verified without the game; task 8 is
marked `[!]` in `docs/CLOUD_TASKS.md` with that reason. Documentation only; no patch, no test run needed (no code changed).

State of the queue (all on unmerged branches, start from `vu1-native`, patches 0063-0068 are independent apart from
one-line conflicts in the test lists): task 2 `cloud/2026-12-07-iop-thread-audit` (0063), task 3 `...-heap-jumps` (0064),
task 4 `...-iop-interp-bench` (0065), task 5 `...-nlg-return2` (0066), task 6 `...-discord-rpc` (0067), FTOI test
`...-ftoi-test-volatile` (0068). Tick tasks 2-6 when merging.

Windows: nothing to verify for this branch. Suggested next cloud tasks: write new ones once the branches above are merged.
