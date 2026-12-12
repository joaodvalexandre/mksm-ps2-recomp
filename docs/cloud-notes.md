# Cloud notes - 2026-12-12, task 18 (the game's title out of the patches)

Branch `cloud/2026-12-12-title-out-of-patches`, from `origin/vu1-native`.

## Done
- 13 patches reworded (title -> "MKSM"); text only, no code change except string literals in tests (`0023`, `0067`).
- All patches apply in order on the pinned tree; no title left in the patched sources (upstream's games database aside).
- Linux tests (`scripts/linux-tests.sh`): all suites pass, ps2x_tests 545 passed, 0 failed.

## Left / for Windows
- Refresh the fork's branch `wushi` from `patches/` (its commits still carry the old comments).
- On Windows: `scripts\build.cmd -Tests` should pass as before. Discord text stays "Playing MKSM".

## Board
Nothing changes: no measurement, no behaviour change.
