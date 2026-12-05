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

Established by task 1 (run on 2026-12-05, Ubuntu 24.04, g++ 13, 2 cores): **`scripts/linux-tests.sh [workdir]`** does
all of it. No `apt` is needed (the cloud has no package mirror); what it does and why:

1. Submodule at `$PS2RecompCommit`, `clean -fdq -e out`, all patches with `git apply --ignore-whitespace` (all apply).
2. raylib 5.5 is fetched by the runtime's CMake and wants X11 development headers (RandR, Xinerama). The script clones
   raylib itself, turns its "cannot disable both Wayland and X11" error into a message, and passes
   `-DFETCHCONTENT_SOURCE_DIR_RAYLIB`, `-DGLFW_BUILD_X11=OFF -DGLFW_BUILD_WAYLAND=OFF`: GLFW builds its null platform
   (the tests open no window). Also `-DOPENGL_INCLUDE_DIR=<empty dir>` and an empty `libGL.so` on the link line.
3. The runtime needs libavcodec, libavformat, libavutil, libswresample, libswscale through pkg-config. Without a system
   package the script builds FFmpeg n7.1 static and minimal (`--disable-programs --disable-autodetect --disable-x86asm`),
   about 4 minutes on 2 cores, once.
4. `-DCMAKE_CXX_FLAGS=-msse4.1` (and C): upstream uses `_mm_extract_epi64`, `_mm_max_epi32`, `_mm_blendv_ps`; MSVC
   needs no flag, GCC does.
5. Configure with `-DPS2X_GS_BACKEND=CPU -DPS2X_IOP_BUILD_TESTS=ON -DPS2X_BUILD_STUDIO=OFF -DPS2X_ENABLE_LTO=OFF`, build
   `ps2x_tests ps2_iop_emulator_tests ps2_iop_import_tests ps2_iop_spu2_tests`: configure 45 s, build about 2.5 minutes
   (254 objects, Release). Rebuilding after a patch change is incremental.
6. Run the three IOP suites from anywhere (under a second each) and `ps2x_tests` **from the `PS2Recomp` directory**
   (the test "VU0 macro mappings cover all S1/S2 enums" reads `instructions.h` by a relative path, and fails elsewhere).
   `ps2_iop_compatibility_tests` exists in `ps2xIOP/CMakeLists.txt` but is not built by the script (not in the
   Windows build either).

Result on Linux: the three IOP suites pass (emulator, import, 9/9 SPU2); `ps2x_tests` 503 of 504 pass. The one failure
is **Linux only**: "VU FTOI saturates and CLIP compares with the magnitude of w" (`ps2_float_semantics_tests.cpp`).
GCC constant-folds `_mm_cvttps_epi32` on the test's constant inputs and saturates to `0x7FFFFFFF` where the CPU gives
`0x80000000`, so the XOR in `ps2_vu_ftoi` yields the wrong value; with non-constant inputs (checked with a `volatile`
operand) the result is right. A test-only artifact; not fixed here (a test written with `volatile` inputs would do).

## Tasks

1. [x] **Linux test build.** Make the recipe above work, write the exact commands in "Building the tests on Linux"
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
