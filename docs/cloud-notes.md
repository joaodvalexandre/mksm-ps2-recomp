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
# Cloud notes - 2026-12-12, task 21 (tests for the settings file)

Branch `cloud/2026-12-12-settings-tests`, from `origin/vu1-native`.

## Done
- `tools/tests/settings_ini_test.cpp`: 105 checks of `src/settings_ini.h`, no source changed.
- `docs/research/2026-12-12-settings-review.md`: pinned behavior and four findings (not fixed).

## Left
- `save()` / `load()` in `z_settings.cpp` use Windows APIs: not run here. Findings 1 and 2 are decisions for the owner.
- Tasks 18 and 20 have their own cloud branches (unmerged on `vu1-native`; their boxes are still `[ ]` there).

## Verify on Windows / anywhere
`g++ -std=c++17 -I src tools/tests/settings_ini_test.cpp -o /tmp/t && /tmp/t` prints `105 checks, 0 failures`.

## Board
Nothing changes: no measurement, no behaviour change.
# Cloud notes - 2026-12-12, task 22 (review of the front-end menu code)

Branch `cloud/2026-12-12-frontend-menu-review`, from `origin/vu1-native`. Tasks 18, 20 and 21 have their own cloud
branches (unmerged; their boxes are `[ ]` on `vu1-native`), so this run took 22.

## Done
- `docs/research/2026-12-12-frontend-menu-review.md`: certain vs inferred findings; no source change.

## Left / for Windows
- Add the two diagnostics of the note (hook re-entry log in `hookedCall`; per-second count of `kFontDraw` calls) and run
  `MKSM_TRACE_LABELS=1` on the main menu and the Options PC Settings page. Look for `entered again` lines and for a
  draw count near 127.
- Verified by tests: nothing (documentation only; no test applies).

## Board
Nothing changes: no measurement. The flicker stays "open" with two new candidates (not verified).
# Cloud notes - 2026-12-12, task 26 (the patches and upstream)

Branch `cloud/2026-12-12-patches-upstream`, from `origin/vu1-native`. Tasks 18, 20, 21, 22, 23 have their own cloud
branches (unmerged; boxes still `[ ]` on `vu1-native`); 24 and 25 need 23's branch, so this run took 26.

## Done
- `docs/research/2026-12-12-patches-upstream.md`: groups, verdicts (suits upstream / needs cleanup / game-specific /
  probably superseded), offer order, and how far upstream `main` moved. No code changed.
- Verified by commands: all 77 patches apply on the pin; the stack merged with `main` conflicts in 32 files; the
  pin is an ancestor of `main` (25 commits, one of them `ccc1655` with 90 files).

## Inferred (not built)
- Which patches `ccc1655` supersedes (read from its message and greps of `main`); that upstream's SPU2 competes with
  ours (0040-0045, 0074).

## Left / for Windows
- Before moving the pin: compare behaviour of the "superseded" patches against `main`'s version, in the game. Nothing
  to run now.

## Board
No change: no measurement. Optional line for the owner: "upstream main is 25 commits ahead of the pin; one of them
(boot hangs, 90 files) overlaps ~15 of our patches and adds its own SPU2" (from the research note; not a game result).
# Cloud notes - 2026-12-12, task 27 (the launcher's save manager)

Branch `cloud/2026-12-12-save-manager`, from `origin/vu1-native`.

## Done (verified by tests on Linux, synthetic files only)
- `docs/research/2026-12-12-save-manager.md`: the save's parts, the page's design, what each action keeps safe.
- `saves::copySlot` in `launcher/src/saves.*` (copy a saved game within a save or into another save, CRC rewritten,
  backup only when it writes) and its checks in `launcher/tests/launcher_tests.cpp`.
- `tools/save_tool.py`: `copy-slot`, `parts`, `diff`; tests in `tools/tests/test_save_tool.py`.
- Linux build of the launcher tests (no Windows needed): `g++ -std=c++17 -I launcher/src -I src
  launcher/tests/launcher_tests.cpp launcher/src/{iso9660,launcher_core,saves,steam_shortcuts,updates}.cpp` -> 154
  checks, 0 failed.

## Left
- The Saves page's buttons (copy, export/import one saved game, parts lines): Windows, ImGui.
- Where the unlocks are kept: unknown (world data 0x6A4-0x1327 or the header table, inferred). Needs the game.
- A guard that disables writes while the game runs; the Time column's offset.

## Verify on Windows
- `scripts\build.cmd -LauncherOnly` (runs `launcher_tests`): expect all checks pass, including the new copy ones.
- The probe: `python tools\save_tool.py diff a.sav b.sav` on a save before and after one unlock; the output names
  the changed part ("world", "header", "slot n +0x..").

## Board
Nothing changes: no measurement. (No artifact tools in this run.) Optional line: "save manager: design written,
copy of a saved game added; unlocks' location not yet found".
