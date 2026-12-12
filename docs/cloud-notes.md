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
