# Cloud notes - 2026-12-09, task 13 (resume entries, `patches/0075`)

Branch `cloud/2026-12-09-resume-wrap`, from `origin/vu1-native`. Task 12 (save tool) was already done on the
unmerged branch `cloud/2026-12-09-save-tool` (see its notes), so this run took task 13.

## Done (verified by tests on Linux: ps2x_tests 538/538, the three IOP suites pass)
- `PS2Recomp::replaceFunctionWithResumes(start, end, wrapper, &original)` (runtime patch `0075`, marked `// MKSM:`),
  with a scheduler test that suspends a wrapped function and checks the resume goes through the wrapper.
- The patch applies after patches 0001-0074 with `git apply --ignore-whitespace`.

## Not done / needs Windows
- `src/mksm_overrides.cpp` still uses its own `installGuestHook`. To switch (needs a build and a run with the game):
  replace its loop with `hook.address`/`end` -> `runtime.replaceFunctionWithResumes(hook.address, hook.end,
  wrapper, &hook.original) > 0`, keeping the `firstWord` check. Behavior should be identical.
- Verify: `scripts\build.cmd -Tests` then the ps2x_tests output contains "replaceFunctionWithResumes wraps a
  suspended function's resume entry too ... [Passed]"; after the switch, Square on the Load Game screen still opens
  "Delete saved game?" and deletes (log "saved game N deleted").
- Not covered: a second wrapper over an already wrapped function (stacks, since the owner is then the first wrapper).
