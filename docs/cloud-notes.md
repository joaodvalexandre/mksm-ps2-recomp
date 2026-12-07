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
