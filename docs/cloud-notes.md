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
