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
