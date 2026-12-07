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
