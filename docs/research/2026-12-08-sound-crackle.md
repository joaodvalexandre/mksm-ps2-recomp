# Sound crackle without an underrun (task 10, cloud run 2026-12-08)

Method: read the sound path (`ps2_spu2_output.cpp/.h`, `ps2_runtime.cpp` stream callback and `iopThreadLoop`,
`iop_libsd.cpp` pacing, `iop_spu2.cpp` mixer) with patches 0001-0071 applied. Nothing was built or run: no game, no
audio device. "Certain" = read in the code; "inferred" = reasoning; nothing here was heard. A web search for how PCSX2
and other ports buffer found no usable page, so section (a)/(b) are from general knowledge and are marked as such.

## What the existing trace can and cannot see

`MKSM_TRACE_AUDIO` watches only the **output ring** (IOP thread -> raylib callback). Certain: the ring is refilled to a
fixed 60 ms level by construction (`framesWanted`), so "level 2400-2880 of 2880, no gap" says the IOP *thread* keeps
up with the *device*. It says nothing about what the SPU2 mixed: stale, repeated, clicked or mis-timed PCM looks
perfect to it. So "crackle with no reported gap" is expected to come from **before** the ring (the data the SPU2
mixes) or **after** it (raylib/device), not from the ring.

## Candidates, ranked

1. **Source-side starvation: the driver's PCM half is played before the EE/IOP refilled it (inferred, most likely).**
   The menu music is CRI ADX through CRI_ADXI's ADMA ring (two halves; the SPU2 fetches a half, interrupts, the driver
   thread refills the other half). The PCM is produced upstream (the EE's ADXT server, run once per frame, hands data
   to the IOP). If it is late, the SPU2 still fetches the half (it never waits for data) and plays the old content:
   a repeated 1024-frame block, heard as buzz/crackle, with the output ring perfectly full. Certain: `servicePaced`
   gives up the hold after `kHoldCycles` (3 ms of IOP time) and "goes on" (`m_holdTimeouts`); the SPU2 already counts
   `repeated_blocks` (identical non-silent block fetched twice from the same ring slot) and `holds`/`hold_timeouts`.
   These are only in the F1 debug panel's IOP page (`appendDebugMetrics`), not in the log. Why it tracks fps
   (inferred): the EE feeds once per frame; below 60 fps the feed is late or bursty. Why "from the start" in the menu
   (inferred): the producer's pacing is the EE's vblank (host clock) while the consumer is the device clock (see 2).
2. **Two clocks for one stream (inferred).** On the console the SPU2 frame clock, the IOP timers and the vblank derive
   from related crystals. Here the SPU2 runs at the **device's** clock (frames mixed = what the ring is short of), the
   IOP's cycle clock follows the **host steady clock** (`iopThreadLoop`, `targetEeCycle`), and the EE vblank follows
   the host clock too. A few hundred ppm of difference makes the producer gain or lose one block every tens of seconds:
   an occasional repeated or skipped block (a click), also counted by `repeated_blocks`. Not continuous crackle.
3. **Volume sweeps applied at once (certain in code, effect inferred).** `volumeOf` (`iop_spu2.cpp`): sweep-mode voice
   and master volumes jump to 0 or 0x3FFF instead of ramping. Any game fade or SFX using sweeps produces a step =
   a click at each volume change. Also the ADSR release for exponential rates truncates `step * envelope / 0x8000`
   to 0 at low envelope values, so a releasing voice can hang near zero instead of ending (no crackle, stuck voice).
4. **Mixer quality (certain, small effect).** Linear interpolation instead of the hardware's 4-point gaussian (aliasing,
   hiss on pitched voices), no reverb, no noise or pitch modulation. These change timbre, not crackle. The master
   path sums unclamped core outputs and clamps once at the end (no overflow wrap: 64-bit products), which is safe.
5. **raylib / device side (inferred).** (a) The stream callback runs under raylib's audio lock; any raylib audio call
   from the game thread (the legacy `PS2AudioBackend` sounds, volume) can delay a period. (b) If the device is not
   48 kHz (44.1 kHz is common on Windows) raylib resamples 48000->device with miniaudio's linear resampler: not
   crackle, but it ties the callback sizes to odd counts. (c) `std::this_thread::sleep_until` 1 ms on Windows can
   wake only every ~15.6 ms when the timer resolution is the default; the 60 ms ring covers that, but the SPU2 then
   mixes in ~15 ms bursts and interrupts reach the driver in bursts (harmless unless 1 also holds).
6. **IOP thread starved by host load** (the GS thread spins, VIF1 worker, paraLLEl-GS): would show as `missing` /
   `gaps` in the trace, which the owner does not see. Unlikely.

## How other implementations do it (general knowledge, not checked this run)

- PCSX2's SPU2 mixes one frame every 768 IOP cycles from the *emulated* clock, pushes into a ring, and its output
  stage (TimeStretch with SoundTouch, or async mode) changes the playback speed to follow how fast emulation runs, so
  a slow emulation is heard as slower/stretched sound instead of gaps or repeats. The ring fill level is the control
  variable. Here the opposite choice was made (the SPU2 follows the device), which keeps the sound at real speed but
  moves the speed mismatch to the **data the game feeds** (candidates 1 and 2).
- Dynamic rate control (libretro) resamples by a few hundred ppm to hold a ring level: the standard answer to candidate 2.
- No native PS2 recompilation port was verified as using anything different; none found.

## What a Windows run should log to tell them apart

Run a menu minute and a slow scene with `MKSM_TRACE_AUDIO=1` and the F1 panel's IOP page (spu2 row):

- `repeated_blocks`, `holds`, `hold_timeouts`, `input_interrupts` before and after 60 s. If `repeated_blocks` grows
  with the crackle (several per second when fps is low, a few per minute in the menu): candidates 1/2. If it stays
  at 0 while crackle is heard: candidates 3-5 (output side or mixer).
- `MKSM_AUDIO_WAV=<file>` (what the SPU2 mixed, before the ring and the device): if the WAV itself has the crackle,
  the cause is before the ring (1-4). If the WAV is clean but the speakers crackle, it is raylib/device (5).
  Compare the WAV with the ADX decoded offline (as done 2026-11) to see repeated 1024-frame blocks.
- `PS2X_AUDIO_LATENCY=200`: if crackle disappears, a late producer or bursts (1, 5c); if unchanged, not buffering.
- `PS2X_IOP_THREAD=0`: whether the thread change altered it.

## Not done, and why

No patch. A time-stretching output (`PS2X_AUDIO_STRETCH`) would address candidate 2 at best; the evidence points to 1,
which stretching the *output* cannot cure (the repeated block is already in the mixed data). Suggested next steps once
the Windows numbers exist: (i) log `repeated_blocks`/`holds`/`hold_timeouts` in the 5 s `[mksm-audio]` line (needs a
runtime hook to the IOP metrics, small); (ii) if 1, find why the refill is late (EE feed timing, the 3 ms hold limit);
(iii) ramp sweep-mode volumes (3) behind a toggle with a unit test.
