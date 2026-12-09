# Cloud notes - 2026-12-09, task 14 (second-monitor sound, research)

Branch `cloud/2026-12-09-second-monitor-sound`, from `origin/vu1-native`. Tasks 12 (`cloud/2026-12-09-save-tool`) and
13 (`cloud/2026-12-09-resume-wrap`, patch 0075) were done earlier today on unmerged branches, so this run took 14.

## Done (read from the code; nothing run)
- `docs/research/2026-12-09-second-monitor-sound.md`: what is certain, six candidates ranked, a four-run test table.
- Task 14 ticked, `docs/MKSM.md` section added. No code, no patch, so no tests were needed or run.

## Verify on Windows
Run the intro four times with `MKSM_TRACE_AUDIO=1 MKSM_AUDIO_WAV=logs\mix.wav` (movies on): A `MKSM_VOLUME=10` primary
monitor; B `MKSM_MONITOR=2` no volume; C both (the failing case); D `MKSM_MONITOR=2` with Windows' default output on the
primary's device. Look at the `[mksm-audio]` line (`mixed=` 240000 per 5 s is full rate; `drained by the device` or
`host clock`), the `spu2:` holds, the window title FPS, and whether `mix.wav` has music. How to read each outcome is in
the note's last table.

## Left
- The runs above. If the frame rate on monitor 2 is low, the next step is the EE's feed to the movie/menu streams.
- Tasks 15, 16, 17 are still open; 12 and 13 wait for a merge.
