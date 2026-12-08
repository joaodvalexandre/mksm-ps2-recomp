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
