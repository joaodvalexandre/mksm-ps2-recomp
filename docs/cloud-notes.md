# Cloud notes (2026-12-05, branch cloud/2026-12-05-linux-tests)

Done: task 1 (Linux test build). `scripts/linux-tests.sh` + the recipe in `docs/CLOUD_TASKS.md`. Verified on Linux
by running it end to end: IOP emulator, import and SPU2 suites pass; `ps2x_tests` 503/504, the failure being the
GCC constant-folding artifact of "VU FTOI saturates..." (explained in CLOUD_TASKS.md; inferred as test-only, shown with a
`volatile` operand).

Left: tasks 2-5. Task 2 (IOP interpreter benchmark) can now use the recipe: build target `ps2_iop_emulator_tests`
in `/tmp/mksm-linux/build` (re-run the script, or `cmake --build /tmp/mksm-linux/build --target ...`).

Windows: nothing in the game or the patches changed, so no game check is needed. Optional: on Windows,
`scripts\\build.cmd -Tests` should still report all tests passing (unchanged). Cherry-pick/merge is safe.
