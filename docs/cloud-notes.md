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
