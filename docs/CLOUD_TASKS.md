# Cloud tasks

Work queue for the cloud scheduled task "MKSM cloud developer" (started by hand by the owner). The cloud agent has
the repository but no game files, no Windows and no GPU: it cannot generate the game's code or run the game, only
build and run PS2Recomp's tests on Linux. Its work is merged into `vu1-native` on Windows after a build and a run of
the game. The rules in `AGENTS.md` apply; this file adds the cloud-specific ones.

## Rules for a cloud run

- Start from the latest `origin/vu1-native`; create a new branch `cloud/<YYYY-MM-DD>-<short-topic>` (add `-2`, `-3`
  if the name exists) and do all the work there. Never commit to or merge into `vu1-native`, `master`,
  `pal-restart`, `sound` or `archive/*`. Push only the new branch.
- One task per run: the first task below that is not done and not blocked (or a task an earlier run left half done,
  per `docs/cloud-notes.md` on the latest `cloud/*` branch).
- A change to PS2Recomp is a patch in `patches/` (next free number, `NNNN-topic.patch`), as small as possible,
  marked `// MKSM:`, with a regression test in `ps2xTest` or `ps2xIOP/tests`. Build it the way below and run every
  test: all must pass before the commit. Write the patch as `git -C PS2Recomp diff` of only the files you changed,
  relative to the tree with all earlier patches applied; the Windows build applies patches with
  `git apply --ignore-whitespace` and the PS2Recomp sources use CRLF line endings: keep them.
- What cannot be verified without the game stays off by default behind an `MKSM_*` (or `PS2X_*`) toggle, documented.
- English only. Never add game files, generated code, captures, or GitHub Actions workflows (the owner removed CI
  on purpose: cost).
- At the end: tick the task here (`[x]`, or `[!]` with the reason when blocked), add what was tried and measured to
  `docs/MKSM.md` (a short section dated that day, "cloud" in its title), update `docs/cloud-notes.md` (what is done,
  what is left, how to verify it on Windows: the command and the output to look for), commit, push the branch, and
  send a push notification starting with "MKSM:" naming the branch and the result.
- Budget: about 45 minutes. Stop at a working, tested state, even if the task is not finished.

## Building the tests on Linux

Not established yet: task 1 writes the recipe here. Starting point: `git submodule update --init PS2Recomp`, check out
the commit in `scripts/common.ps1` (`$PS2RecompCommit`), `git -C PS2Recomp clean -fdq`, apply `patches/*.patch` in
name order with `git -C PS2Recomp apply --ignore-whitespace`, then configure PS2Recomp with CMake and Ninja for the
test targets only (`ps2x_tests`, `ps2_iop_emulator_tests`, `ps2_iop_import_tests`, `ps2_iop_spu2_tests`), with the
CPU GS backend (`-DPS2X_GS_BACKEND=CPU`) so that no Vulkan or paraLLEl-GS checkout is needed.

## Tasks

1. [ ] **Linux test build.** Make the recipe above work, write the exact commands in "Building the tests on Linux"
   (packages to install, configure and build lines, how long it takes), and note any test that fails on Linux but
   not on Windows (do not fix those in this task; list them).
2. [ ] **A faster IOP interpreter.** The IOP takes 17 % of the game thread in 3D, about 50 ns an instruction
   (`ps2xIOP/src/emulator/iop_emulator.cpp`: `runCycles`, `runCpu`, `step`; `core/iop_cpu.cpp`: `executeInstruction`;
   `core/iop_memory.cpp`: `read32`; `imports/iop_imports.cpp`: `decode`, called for every instruction;
   `core/iop_kernel.cpp`: `beginNextReady`, two walks of a `std::map` of threads per slice). Write a micro-benchmark
   (a test-sized synthetic IRX that loops, run for a fixed number of cycles, instructions per second printed), then
   make the hot path cheaper without changing behaviour: e.g. test the import-stub pattern only on `jr $ra`, keep
   RAM reads inline, avoid per-instruction work that only matters on interrupts or DMA, a cheaper ready-thread pick.
   One patch with the benchmark numbers before and after in its commit message; every existing test must pass.
3. [ ] **What calls `_NLG_Return2`.** On Windows the host profiler attributes 12 % of the game thread to
   `_NLG_Return2` (MSVC's runtime helper for non-local gotos: C++ exception unwinding and `longjmp`), plus 2 % in
   `_intrinsic_setjmpex`. Find in the runtime (`ps2xRuntime`: guest branch dispatch `PS2Runtime::dispatchGuestBranch`,
   the EE scheduler and its thread switches, the recompiler's generated code patterns in `ps2xRecomp`) where
   `setjmp`/`longjmp` or exceptions run on a hot path, and how often per frame they would run. Write the finding in
   `docs/research/<date>-nlg-return.md` (certain vs inferred) and, if a fix is clear and testable, make it a patch
   behind a toggle.
4. [ ] **VU0 microprograms in `tools/vu1gen`.** VU0 microprograms run in upstream's interpreter (18 % of the game
   thread). Read `tools/vu1gen/PROGRESS.md` and the generator; list what differs for VU0 (memory sizes, VU0's
   registers mapped into VU1's space, the way VU0 programs are started from EE code: `PS2Runtime::executeVU0Microprogram`,
   VCALLMS/VCALLMSR) and make the generator able to translate a VU0 program image, tested on synthetic programs
   against the interpreter. The game's real VU0 images are extracted on Windows later (the cloud has no ELF).
5. [ ] **Small cleanups.** The leftovers listed in `docs/MKSM.md` (audit notes, diagnostics marked as removable once
   their problem was solved), each a small commit; nothing that changes what the game does.
