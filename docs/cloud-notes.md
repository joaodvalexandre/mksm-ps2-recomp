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
