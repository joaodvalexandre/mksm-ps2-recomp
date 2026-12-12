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
