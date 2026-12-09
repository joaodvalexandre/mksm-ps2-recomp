# No sound with the window on the second monitor (cloud research, 2026-12-09)

Task 14 of `docs/CLOUD_TASKS.md`. Read from the patched tree (`origin/vu1-native`, patches 0001-0074 applied). Nothing
here was run: there is no game, no audio device and no second monitor in the cloud. "Certain" means read in the code;
"inferred" is a hypothesis for a Windows run to confirm or kill.

## What is certain from the code

1. **`MKSM_MONITOR` only moves the window** (`placeWindowLoop`, `src/mksm_overrides.cpp`). A detached thread polls
   `EnumWindows` for the GLFW window (up to 30 s), then calls `SetWindowPos` (`SWP_NOSIZE`) and moves the console. It
   touches no audio and no raylib state. `SetWindowPos` from a foreign thread is synchronous: it sends
   `WM_WINDOWPOSCHANGING/CHANGED` to the window's thread and waits until that thread pumps messages, so it can stall
   the thread that runs raylib's loop for a moment, never the audio callback.
2. **`MKSM_VOLUME=10` is `SetMasterVolume(0.10)`** on raylib's miniaudio engine (`startVolume`): a linear gain of 0.1,
   i.e. -20 dB, once `IsAudioDeviceReady()`. Quiet, not silent; it applies to the SPU2 stream and nothing else in the
   process. It does not touch the ring: `MKSM_TRACE_AUDIO` and `MKSM_AUDIO_WAV` see the mix before the gain.
3. **The audio device is chosen once, in `InitAudioDevice()`** (`ps2_runtime.cpp`, before the GPU backend and
   `SetTargetFPS(60)`): miniaudio opens the Windows default output device at that moment. Moving a window to another
   monitor does not change the default device, and the device is not reopened later. The stream is 48 kHz stereo
   `int16`; miniaudio resamples to the device rate, so a monitor or device at another rate does not change how many
   frames the callback asks for per second of device time.
4. **The SPU2 is paced by the sink, not by the EE** (`ps2_spu2_output.h`, `IopLibsd::mixPaced`). `framesWanted()` is
   what the ring is short of its target (60 ms); with a device attached, the device's reads are the clock. If the
   device stops reading for 250 ms (`DeviceStallNs`), the host clock drains the ring instead (48,000 frames a second),
   so a dead or sleeping device gives **full-rate mixing and silence**, not a halved counter.
5. **The IOP thread cannot trail the host clock** (`iopThreadLoop`, `ps2_iop_clock.h`): its target EE cycle is
   `max(EE cycles accounted by the game thread, host time)`, in 1 ms ticks, budget 75 %. A slow game thread does not
   slow the IOP's clock below real time.
6. **What the "holds" counter counts** (`IopLibsd::servicePaced`): one hold per delivered block-transfer interrupt of a
   libsd transfer handler (a half of an auto-DMA buffer in loop mode). 938 per 5 s is 187.6 a second, i.e. one
   interrupt per 256 frames at 48 kHz: one stream's rate. 469 is exactly half of that. So at 469 either the SPU2
   advanced half as many frames, **or half of the interrupts stopped** (a stream whose halves are no longer refilled
   or no longer transferred), or the stream runs at half the rate. The counter alone cannot tell these apart; the
   `[mksm-audio]` line (frames mixed and played per 5 s) can: 240,000 mixed per 5 s is full rate.
7. The game thread's present path is raylib's `EndDrawing()` with `SetTargetFPS(60)` (a software wait) plus the GPU
   backend's own presentation; the EE's vertical-blank tick comes from the scheduler (`currentVSyncTick`), not from the
   monitor. Nothing in the runtime reads the monitor's refresh rate.

## Candidates, ranked (all inferred)

1. **The guest's sound streams starve, which the monitor changes only through the game thread's speed.** The silent
   runs had the movies on (default since 0072/0073) and went silent right after the Midway logo; the movie sound and
   the menu's ADX stream are fed by the EE (CD stream, SIF) to IOP drivers that refill the half after each interrupt.
   If presenting on the second monitor slows the render or game thread (a monitor at another refresh rate, the
   swapchain on another GPU or adapter, DPI scaling, the placement thread's `SetWindowPos` stall during the intro),
   the EE feeds the streams late, the drivers stop or skip refills, and the interrupts and the sound drop together
   (holds 469, mix silent). This fits "holds exactly halved" better than a device fault and fits "the mix itself was
   silent" (the owner's note: music in the mix only in the last seconds of one run). Against it: the 2026-12-09
   afternoon runs on the primary monitor had the same movies and 935-940 holds.
   *Tell apart:* the window title's frame rate and the `[gs]`/frame lines of the silent run (is it 60 or 30?);
   `MKSM_TRACE_AUDIO=1` `mixed=` per 5 s; the F1 panel's IOP counters (`hold_timeouts`, `interrupts`).
2. **The device is not the one the owner listens to, or is asleep.** The default output may be the second monitor's
   HDMI/DisplayPort endpoint (its own speakers or a muted endpoint) while the headphones or speakers sit on the
   primary; with 10 % gain on top, "heard nothing" is plausible even with music in the mix. A sleeping monitor
   endpoint shows as full-rate mixing, `drained by the host clock` in the trace, and silence (certain item 4).
   *Tell apart:* `[mksm-audio] ... drained by the device` vs `host clock`; Windows' Volume Mixer meter for the game
   while it plays; run once with the default device moved to the primary's output.
3. **`MKSM_VOLUME=10` combined with a quiet endpoint.** -20 dB on a low system volume. *Tell apart:* the same run with
   `MKSM_VOLUME` unset, and with `MKSM_AUDIO_WAV=<file>` (the recording is taken before the gain and the device, so
   audible music in it clears the SPU2 and points to items 2 and 3).
4. **A confound in the night's build, not the monitor.** The four silent runs were the only ones with both settings,
   but also the only ones of that night's build (movies on, patches 0072/0073, 0074 tried and reverted). The
   afternoon runs had sound. *Tell apart:* the same build on the primary monitor with `MKSM_VOLUME=10`: silent means
   the build, sound means the monitor (this is the cheapest single run and splits candidates 1/2 from 4).
5. **The placement thread racing the start of the window or the audio device.** The thread waits for a visible GLFW
   window, which exists before `InitAudioDevice()`, so `SetWindowPos` can run while the audio device is opening on the
   same thread that is blocked in it. Cannot touch the stream's rate or content; at worst a stall of the thread
   pumping window messages. Least likely.
6. A monitor at 30 or 120 Hz halving or doubling the counter directly: **ruled out by the code** (items 4, 5, 7): neither
   the SPU2's clock nor the IOP's reads the refresh rate; only candidate 1's indirect route remains.

## What a Windows run should log

Run the same intro (the movies on) four times, each with `MKSM_TRACE_AUDIO=1`, `MKSM_AUDIO_WAV=logs\mix.wav` and the
spu2 trace line the previous runs used, and note the window title's frame rate at 15 s, 30 s, 60 s:

| run | MKSM_MONITOR | MKSM_VOLUME | what each outcome means |
|---|---|---|---|
| A | unset | 10 | silent: the build or the volume, not the monitor (4); sound: the monitor matters |
| B | 2 | unset | silent: the monitor, not the volume; sound: the volume with a quiet endpoint (3) |
| C | 2 | 10 | the original case: look at `mixed=` (240,000 per 5 s = full rate), `drained by`, holds, FPS |
| D | 2 | unset, default output device set to the primary's | silent here and not in B: the endpoint (2) |

Reading C: `mixed` full and `drained by the host clock` is the device (2); `mixed` full and `drained by the device`
with sound in `mix.wav` is the endpoint or the gain (2, 3); `mixed` halved or `mix.wav` silent with the FPS low is
candidate 1. If candidate 1 holds, the next log is the EE's feed to the streams (the CD stream reads and the SIF
transfers of the movie's ADX) on the second monitor against the primary.

## Fix

None. Nothing here can be shown by a test without the device and the monitor, and the code paths read show no defect.
