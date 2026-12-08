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
