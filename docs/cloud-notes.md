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
# Cloud notes - 2026-12-12, task 20 (the text pack checker knows the port's strings)

Branch `cloud/2026-12-12-pack-checker-port-keys`, from `origin/vu1-native`. Task 18 was already done on branch
`cloud/2026-12-12-title-out-of-patches` (not merged, its box is still open in this branch's `CLOUD_TASKS.md`: tick it
when merging), so this run took task 20.

## Done
- `tools/text_pack.py`: `[port]` keys read from `kPortStrings` (source beside the tool), fallback `PORT_STRINGS`.
- Test that the fallback equals the source table; docs/TRANSLATING.md has the key table.
- Verified by tests: `python -m unittest discover -s tools/tests` -> 51 tests OK (1 skipped, as before).

## Left / for Windows
- Nothing needs the game. After adding a port string to `kPortStrings`, update `PORT_STRINGS` (the test fails until then).
- Check: `python tools\text_pack.py check Packs\lang\pt-PT.txt` shows no "unknown [port] key" for `label_*` / `pc_*`.

## Board
Nothing changes: a tool change, no measurement.
