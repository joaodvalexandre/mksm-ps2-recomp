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
