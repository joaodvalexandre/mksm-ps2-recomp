# Cloud notes (2026-12-07, branch cloud/2026-12-07-ftoi-test-volatile)

Done: part of task 8. `patches/0068-ftoi-test-volatile-inputs.patch` makes the "VU FTOI saturates..." test use volatile
inputs, which removes the only Linux failure (GCC constant folding). Test code only; nothing in the game changes.

Verified (Linux, `scripts/linux-tests.sh`, all patches up to 0062 plus 0068): three IOP suites pass, `ps2x_tests` 521/521.
Inferred only: that the Windows result is unchanged (volatile inputs give the same values on MSVC).

Left: tasks 2-6 are done on their own unmerged branches (patches 0063-0067, see their notes; tick them when merging).
0068 is independent of them (same test file as no other branch). Remaining task 8 leftovers need the game.

Windows: `scripts\build.cmd -Tests` should report all tests passing. No game check needed.
