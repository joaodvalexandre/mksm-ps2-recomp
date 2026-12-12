# The patches and upstream PS2Recomp (cloud research, 2026-12-12, task 26)

No code changed. Method: the 77 files of `patches/` applied in order on the pinned `e563698` (all apply, as the build
does), then compared with `ran-j/PS2Recomp` `main` at `a25c97a` (2026-12-11). Certain = a command's output;
inferred = read from commit titles, comments and greps, not built or run.

## 1. How far upstream moved (certain)

`e563698..main` is 25 commits (the pin is an ancestor of `main`). 24 are small (1 to 5 files, 1 to 250 lines). One is
huge: **`ccc1655` "Fix boot hangs from BIOS-only CD search and IOP module loading paths (#359)": 90 files, +14473
-877.** Its message lists about 50 items. Many of them are things our patches also do (below). Because it rewrites
`GS.cpp`, `ps2_runtime.cpp`, `ps2_memory.cpp`, `iop_emulator.cpp`, `iop_spu2.*`, the tests and the CMake files, almost
every patch that touches those files conflicts textually, small or not.

Whole stack (all 77 patches as commits on the pin, `git merge-tree --write-tree` with `main`): **conflicts in 32
files**: `ps2xIOP/{CMakeLists.txt, core/iop_kernel.cpp, iop_memory.{cpp,h}, iop_spu2.{cpp,h}, imports/iop_sysclib.cpp,
iop_emulator.cpp}` and three IOP test files, `control_flow_emitter.cpp`, `fpu_translator.cpp`, `special_translator.cpp`,
`ps2xRuntime/CMakeLists.txt`, `cmake/ReleaseMode.cmake`, `EeScheduler.cpp`, `Stubs/{DMA,GS}.cpp`, `Support.h`,
`Syscalls/{System,Thread}.cpp`, `ps2_memory.cpp`, `ps2_runtime.cpp`, `ps2_vif1_interpreter.cpp`, `ps2xTest/CMakeLists.txt`,
`main.cpp` and seven test files (`ps2_gs_tests.cpp`, `ps2_memory_tests.cpp`, and others; many test conflicts are two
sides appending tests at the same place, trivial to resolve). Applied one by one with `git apply --3way` onto `main`
(skipping a patch that conflicts, so later ones lose context): only 15 of 77 go in clean; this number is a lower
bound, not a measure, because of the cascade. Not resolved, as asked.

The 24 small commits that overlap our work (inferred from titles and a grep of `main`):

| Upstream | Overlaps with |
|---|---|
| `5810e20`, `acf2354`, `5261e83` (thread syscalls return the id, priority restore), part of `ccc1655` (SuspendThread/ResumeThread, ChangeThreadPriority returns the old priority) | 0004, 0072 |
| `fdeaa66` MOVZ/MOVN, `7214150` PSLLH/PSRLH/PSRAH, `4a2fad2` CVT.S.W, `de1bf51` VCALLMSR | 0010, 0031, 0032 (same area, other instructions; no duplicate seen) |
| `4977b3d` EFU numbering, `9f3e303` vf0 in a pair, `4056daf` VU memories special address | 0050, 0001 (same files, other lines) |
| `0c8516b` MPG wraps in micro memory, `0d4ef9d`, `a25c97a` DMA chains and QWC | 0028, 0033, 0051, 0053, 0056, 0069 (same functions; compare by hand) |
| `9a095c3` IOP timer, `abaf0ca` IOP DeleteThread | 0055, 0060 tests only |
| `3df8710` SSE4.1 for GCC/Clang in CMake | our `scripts/linux-tests.sh` passes `-msse4.1` itself: no longer needed (inferred) |
| `e787811` VU0 mapping test independent of cwd | our note "run ps2x_tests from the PS2Recomp directory" is obsolete (inferred) |
| `2ab89fa`, `61bad59`, `0ce49d1`, `86030f5`, `cdcf3f0`, `4c7e184`, `d13b819` | build and recompiler fixes, no overlap |

## 2. What `ccc1655` already does of ours (inferred from its message and greps of `main`)

Present in `main` in some form, so the patch is probably superseded and must be compared, not re-sent: **0007**
(`GPR_S64(...) < 0` in the sign branches: identical idea), **0030** (SQRT.S reads ft: same comment), **0004**
(ChangeThreadPriority returns the previous priority), **0008** (async callback stacks below the main stack:
`reserveAsyncCallbackStack`), **0009** (`sceDmaRecvN` as normal-mode receive: `submitDmaRecvNormal`), **0015**
(DMAC address bit 31 = scratchpad), **0011, 0013, 0014, 0021, 0025** (libgraph: DefDBuffDc, draw env and load image
packets, swap clear), **0045** (`look_ctype_table`, ordinal 8), **0072** (Suspend/Resume return the id), **0016**
(libpad2 sockets: other approach), **0073** (upstream now emulates the IPU for MPEG; our "nodata pull" may be
obsolete or need a rework), **0060 and 0062** in part ("keep an IOP thread running across slice ends": our 0060;
"run the IOP in 2048-cycle batches": close to our 0046).

**Bigger: upstream now has its own SPU2** ("Emulate SPU2 voices, sound RAM, DMA and AutoDMA on the IOP and play the
mix on the host", `ps2_audio_stream.*`, 289 lines, `iop_spu2.*` rewritten). That meets our 0040 to 0045, 0074 and
the audio output 0044 head on: two SPU2s. Which one is better is a question for Windows (the enemy sound effect
problem, task 28, is in ours); until measured, ours stays and these patches are not offered.

## 3. The patches, grouped (inferred; "game" = names a game address or behaviour)

Verdicts: **U** suits upstream as it is (after a rebase), **C** needs cleanup first (MKSM names, `MKSM_*` variables,
game addresses, debug code), **G** game- or port-specific, **S** probably superseded (section 2).

- **Recompiler (CPU, COP1, VU0 macro)**: 0001 clip flags (U, a test with a real decode), 0007 (S), 0010 MMI/FPU
  semantics (U, check against `fdeaa66`/`7214150`), 0024 BC2 tests VU1 busy (C: the comment names the game's wait
  loop), 0029 VU0 macro vf0/flags (U, 235 lines), 0030 (S), 0031 divider/FTOI/CLIP (U), 0032 compare/ABS (U),
  0068 test (U, with 0031).
- **GS (HLE and backend)**: 0011, 0013, 0014, 0021, 0025 (S), 0017, 0019, 0022 (host picture: G/C, field blend and
  scaling are the port's), 0026 paraLLEl-GS backend (C: 59 mentions, `MKSM_CRASH_TRACE`, `PS2X_*`; the biggest
  patch; upstream's own CPU backend moved a lot, so a rebase is large), 0047, 0058 GS thread (C), 0077, 0083 picture
  settings and woven high resolution (C).
- **VIF, VU, DMA, GIF**: 0009, 0015 (S), 0028 DIRECT data, 0033 VU1 beside VIF, 0050 XGKICK reset, 0051 chain buffer,
  0053 batched timers, 0056 UNPACK fast path, 0057 PATH1 (all U or C, each small; compare with `0c8516b`,
  `0d4ef9d`, `a25c97a`), 0054 VU0 microprogram handler (U: a general hook), 0059 VIF1 worker thread (C: 321
  lines, `PS2X_VIF1_THREAD`, 42 mentions), 0069 chain tag limit (C: a guard, warning text).
- **EE kernel, threads, timing**: 0004, 0072 (S), 0005 EE clock catches up with the host, 0027 PAL vblank rate,
  0048 interrupts wait for EI, 0052 events fast path, 0070 no time slicing (U or C: they fix the scheduler's
  behaviour, the touched file `EeScheduler.cpp` changed upstream in 3 commits), 0008 (S), 0020 private guest heap,
  0071 runtime guest area, 0075 replace function with resumes (C: a hook for the override module), 0046 batch EE
  cycles, 0063 atomic RPC pool index (U, 32 lines, a bug fix), 0066 trace transfers (C: diagnostic).
- **IOP and sound**: 0006 emulation budget, 0042 module argv (U: upstream passed a byte count), 0049 critical
  sections, 0055 interpreter fast paths, 0065 bench (C), 0060 no time slicing (S in part), 0062 IOP thread (C: 59
  mentions, host budget), 0040 to 0045, 0074 SPU2 and libsd (see the SPU2 question), 0044 audio output, 0078 stereo
  front (G: edits a generated CMake string with `PS2X_RAUDIO_*`, port-only).
- **Host window, settings, tools**: 0002 LTO option (upstream already has `PS2X_ENABLE_LTO` in `ReleaseMode.cmake`;
  ours adds 8 lines, check what), 0003, 0023, 0079 window title and frame counter (G), 0012, 0082 debug panel (C),
  0018 aspect (G), 0061 picture shots (C), 0064 guest write trace (C), 0067 Discord (G), 0076 overlay (G),
  0080 pacing (G), 0081 pad port override (C: a test tool).

## 4. Proposed order to offer (smallest and safest first; each after a rebase on `main` and its test)

1. **0063** (atomic pool index), **0042** (module argv), **0001**, **0032**, **0050**: small, a bug or a cheap fix, a test each.
2. **0010**, **0031** with **0068**, **0029**: recompiler semantics, large tests; compare with `fdeaa66`, `7214150`,
   `4a2fad2`, `de1bf51` first so as not to duplicate.
3. **0024** (reword the comment), **0054**, **0075** (hooks for a game module; explain the use).
4. **0005, 0027, 0048, 0052, 0070**: scheduler timing, one at a time, with the PCSX2 behaviour each one follows.
5. DMA and VIF: 0028, 0033, 0051, 0053, 0056, 0057, 0069 after reading `0c8516b`, `0d4ef9d`, `a25c97a`.
6. Last, if at all: the GS backend (0026, 0047, 0058, 0077, 0083), VIF1 and IOP threads (0059, 0062), SPU2 and audio
   (0040 to 0045, 0074): large, `MKSM_*`/`PS2X_*`, and upstream has its own now.
Never: window, Discord, overlay, pacing, title, picture shots, pad override (the port's own).

## 5. What this means for our build (inferred)

- Moving the pin to `a25c97a` or later is a large job: the first step is to drop the superseded patches (section 2)
  after a diff of behaviour on Windows, then rebase the rest in small groups, building and running the game after each
  (only Windows can). Nothing in this note changes the pin.
- Cheap, safe now: remove `-msse4.1` from `scripts/linux-tests.sh` only when the pin moves (it is needed on the current pin).
- Not checked: whether `main`'s new SPU2 fixes the enemy sound effects; whether the IPU emulation of `main` makes 0073 (the MPEG
  no-data pull) unnecessary.
