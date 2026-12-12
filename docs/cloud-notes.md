# Cloud notes - 2026-12-12, task 28 (enemy sound effects, the sound unit's side)

Branch `cloud/2026-12-12-enemy-sfx`, from `origin/vu1-native`. Tasks 18 to 27 have their own cloud branches (unmerged), so
this run took 28. Patch number 0085 (0084 is on `hd-textures`).

## Done
- `patches/0085-spu2-sweeps-and-voice-trace.patch`: real volume sweeps (`PS2X_SPU2_SWEEP=0` keeps the old at-once rule),
  `MKSM_TRACE_SPU2_VOICES=1`, `PS2X_SPU2_WET_AS_DRY=1`, a count of SPU2 register writes made by IOP code. Tests: `ps2_iop_spu2_tests`
  13/13, all other suites pass (545 `ps2x_tests`).
- `docs/research/2026-12-12-enemy-sfx.md`: candidates ranked, certain vs inferred.

## Left / for Windows
- The sweep change alters every sound that uses a sweep (the player's too): listen to the music, the menu and the player's
  sounds for a changed level or fade; `PS2X_SPU2_SWEEP=0` is the old behaviour.
- Run `MKSM_TRACE_SPU2_VOICES=1 MKSM_TRACE_LIBSD=1 scripts\run.cmd` in the Sub-Zero fight (Wasteland Map 13, `MKSM_DEBUG_MENU=1`).
  Look for: `writes to the SPU2 registers by IOP code` (sceSdProcBatch: lost sound, the likely cause), `UNHEARD ... wet only yes`
  (then try `PS2X_SPU2_WET_AS_DRY=1`), `KON ... (sweep)` with `UNHEARD ... volume now 0x0000`, or `bank not loaded?`.
- Not implemented (cannot be checked without LIBSD.IRX): a native `sceSdProcBatch`, reverb, noise, pitch modulation.

## Board
Artifact tools were not used by this run. Lines for the board: "Sound: enemy effects missing" stays open; next step becomes
"run MKSM_TRACE_SPU2_VOICES in the Sub-Zero fight (patch 0085)". Nothing measured or verified in the game.
