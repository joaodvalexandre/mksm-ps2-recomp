# Cloud notes - 2026-12-08, task 9 (review of patch 0071)

Branch `cloud/2026-12-08-guest-area-review`, from `origin/vu1-native`.

## Done (verified by tests on Linux: ps2x_tests 535/535, IOP suites pass)
- Patch 0071 builds and its test passes.
- Changed `patches/0071-runtime-guest-area.patch` (all 71 patches still apply in order):
  - `setRuntimeGuestArea` now validates and returns bool (base >= 0x20000, 16-byte aligned, stacks above the 0x31000-byte
    pools, top <= RAM end). Reason: the kernel's syscall table mirror lives at 0x11F80 and its probe words at 0x2F0; the
    override's old pool base 0x10000 put the RPC packet pool over 0x11F80.
  - `guestHeapHardLimit()` replaces the literal 0x1F00000 clamp of the runtime allocator once the area has moved.
  - The `PS2Runtime` constructor resets the global pool base; `m_runtimeGuestAreaMoved` is atomic.
  - `src/mksm_overrides.cpp`: area is now pools at 0x20000, stacks 0x54000-0xA0000 (19 invocation stacks).
- Details: `docs/MKSM.md`, "2026-12-08 (cloud) - review of patch 0071".

## Not verified (needs Windows and the game)
- That nothing in the game uses 0x20000-0xA0000 (the earlier scan found no access below 0x100000).
- That 19 invocation stacks of 16 KB are enough (was 20).
- The cutscene fix itself (Wasteland Map 10, 13, 16).

## How to verify on Windows
1. `scripts\build.cmd -Tests` : all tests must pass (the new case is "a moved runtime guest area gives the game its heap
   up to the main stack").
2. `scripts\build.cmd`, run the game: no `[mksm] the runtime guest area was refused` line in `logs\run_err.log`.
3. Load Wasteland Map 10: the cutscene `ws10_rdn` should play (no `E9040818:'buf' is NULL`), and
   `EndOfHeap` should report 0x1FF0000.

# Cloud notes - 2026-12-08, task 10 (sound crackle research)

Branch `cloud/2026-12-08-sound-crackle`, from `origin/vu1-native`. Research only: no code, so no tests were run.
Task 9 was already done on `cloud/2026-12-08-guest-area-review` (not yet merged into `vu1-native`; its notes are on that
branch, and `docs/CLOUD_TASKS.md` here ticks task 9 only there).

## Done
- `docs/research/2026-12-08-sound-crackle.md`: ranked candidates and what to log. Top candidate (inferred): the CRI ADMA
  half is played before it is refilled, so the SPU2 repeats a block; the output trace cannot see that.

## Left
- Log `repeated_blocks`/`holds`/`hold_timeouts` in the `[mksm-audio]` line; ramp sweep-mode volumes; maybe PCSX2-style
  stretching, only if the numbers say clock mismatch.

## How to verify on Windows
1. Menu, one minute: `set MKSM_TRACE_AUDIO=1`, `set MKSM_AUDIO_WAV=menu.wav`, run, then read the F1 panel's IOP page (spu2 row).
   Look for `repeated_blocks` rising while you hear crackle (candidate 1/2); 0 means look at the output side.
2. Open `menu.wav`: crackle in the file = before the ring; clean file = raylib/device.
3. Try `PS2X_AUDIO_LATENCY=200` and `PS2X_IOP_THREAD=0` and note any change.

# Cloud notes - 2026-12-08, task 11 (FMV research)

Branch `cloud/2026-12-08-fmv-research`, from `origin/vu1-native`. Research only, no code, no tests run.
Tasks 9 and 10 were already done on `cloud/2026-12-08-guest-area-review` and `cloud/2026-12-08-sound-crackle`
(not merged into vu1-native, so their ticks are only on those branches).

## Done
- `docs/research/2026-12-08-fmv.md`: no IPU emulation; sceMpeg stubs not covering the data path; the stubs write fixed
  addresses of another game (0x1717BC, 0x171800-0x171820, 0x1209F8/0x120A08, IPU 0x1721E0/0x172230/0x126428); plan A (HLE) / B (IPU).

## Left
- Step 0 trace on Windows, then option A (per-game address table, NODATA callback, bind sceMpegAddBs).

## How to verify on Windows
1. `set MKSM_SKIP_MOVIES=0`, run to the boot movie with the call tracer; list which sceMpeg*/sceIpu*/sceCdSt* run and the
   4 sceMpegAddCallback arguments.
2. Dump 0x1717BC..0x171820 before/after the first sceMpegCreate (PS2X_TRACE_GUEST_WRITES): writes there = the damage claim holds.
