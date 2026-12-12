# Research log: MKSM (PAL, SLES-53524)

Everything tried, with its result, newest entries at the bottom. Addresses are those of `SLES_535.24` unless
marked otherwise. Do not delete findings; correct them when they turn out to be wrong.

## The release

- Disc image: `SLES_535.24.Mortal Kombat Shaolin Monks.iso` (3.36 GB, single layer, PAL), kept outside the
  repository (`D:\Projects\Recomps\iso\` on the development machine). Extracted into `game\` with 7-Zip
  (`7z x <iso> -ogame`): `SLES_535.24` (4,934,920 bytes), `SYSTEM.CNF` (`BOOT2 = cdrom0:\SLES_535.24;1`,
  `VER = 1.02`, `VMODE = PAL`), `FILELIST.DIR`, `GAMEDATA.WAD` to `.WAJ` (seven 270-420 MB archives), `FRONT\`
  (menus, movies, music), `IOP\` (the IRX modules and `IOPRP300.IMG`), `WADCRC.BIN`.
- Executable: entry point `0x0011C038`, `.text` from `0x00100000`. Stripped (no symbols).

## Carried over from the first attempt (2026-10 to 2026-11-03, branch `archive/ntsc-waffle-runtime`)

The first attempt ran on PS2Recomp `c5a9d02` with a 60-patch native runtime taken from a God of War port; it was
abandoned on 2026-11-03 to restart on upstream PS2Recomp. What it established about the game and the recompiler,
independent of that runtime:

- **VU0 clip flags.** The recompiler's `VCLIPw` translation set the clipping flags in the reverse order of the
  hardware (bit 0 must be `x > +w`, bit 1 `x < -w`, then y and z; VU manual, PCSX2 `_vuCLIP`). The game classifies
  every bounding sphere against the frustum with two clips and `andi 0xAAA`; with the bits swapped every object
  was "behind a plane" and nothing in the 3D world was drawn. `patches/0001-vu0-clip-flags.patch` fixes it, with a
  test in `ps2xTest`.
- **Software double libm.** The game ships its own double-precision `floor`, `sqrt`, `log` (software, through
  `dpadd`/`dpmul`/`fptodp`). The recompiler stubs any function whose *name* matches a runtime handler, whatever
  the stubs list says, so naming them after the SDK routed them to the runtime's float handlers: `log(1.0)`
  returned 1.0 and the sound effects played 17 semitones low (the SNDF driver subtracts a base pitch of
  `1200 * log(x) / log(2)` cents that the game computes at init). Keep such functions unnamed (or named
  `libm_dp_*`) so they are recompiled.
- **BC2T/BC2F** must test the VU0 busy state (VPU_STAT bit 0), not the Z flag of the VU0 status register: the
  game's sync path spins with `bc2t .` until VU0 is idle and otherwise never leaves it.
- **DMAC D_STAT.** The VU0 upload path polls `D_STAT` for the channel interrupt bits; a runtime that never sets
  them leaves the fight loader waiting forever.
- **Function map.** A function reached only through a vtable right after a `jr $ra; nop` plus a padding `nop`
  gets merged into the previous function by naive splitting; the level loader calls one of those.
- **Sound.** The sound effects are uploaded by the EE through `SDRDRV.IRX` (RPC `0x80000701`); faking the
  transfers leaves them silent. The ADX music played with a crackle (open). Text flickered on screen (open).
- **Rendering.** Per frame the game sends about 284 KB of 2D GIF data through VIF1 `DIRECT` (full-screen passes,
  HUD, particles) plus the world through VU1 microprograms launched with `MSCAL`/`MSCNT`; the scene is rendered
  into frame buffer `fbp=0x70` and composed with full-screen untextured sprites. Its frustum test is at
  NTSC `0x22C838` (PAL address not yet located).

## 2026-11-03 — restart on upstream PS2Recomp

- Repository wiped (history kept in `archive/ntsc-waffle-runtime`), `PS2Recomp` added as a submodule pinned at
  `e563698` ("GIF: treat FLG=3 like IMAGE everywhere a GIFtag is parsed"), four commits after the previous pin.
  Upstream's runtime has a CPU GS backend, a VU1 interpreter, VIF1, audio, pad, a virtual file system and the IOP
  emulator (`ps2xIOP` runs the disc IRX modules; generic HLE for MCSERV, LIBSD, DBCMAN), windowed through raylib.
  Its README warns that VU and GS performance is very bad and that many hardware paths are stubbed.
- Build: `scripts\build.cmd` (patches, CMake/Ninja, tools, analyzer, generation, runner); `scripts\run.cmd`.
- The disc is served from the files in `game\` (upstream's `sceCdSearchFile` registers each file with a pseudo
  sector number); `MKSM_ISO=<image>` also gives the runtime the image for reads outside those files.
- **First build stopped by the user ("super slow"): the recompiler was hanging on the configuration, not compiling.**
  `ps2_recomp` printed `parsing config` and then sat at 4.6 MB forever. Bisecting the TOML showed every section
  parses; the culprit was a hand-written header comment containing a backspace character (`scripts\build.ps1`
  typed through a non-raw string became `scripts<BS>uild.ps1`): toml11 loops on a control character inside a
  comment instead of rejecting it (worth an upstream report). With the comment rewritten the recompiler finishes
  the whole generation in under a minute: 13,588 functions discovered on the stripped ELF, 0 decode failures.
- **Second build stopped by the user: the final link, not the compile.** All 425 unity objects had compiled in
  about 20 minutes; what then sat there eating memory was `link.exe` with `/LTCG` (upstream's
  `EnableFastReleaseMode` adds `/GL` and `/LTCG` to Release builds). `patches/0002-lto-option.patch` adds
  `PS2X_ENABLE_LTO` (default ON, as upstream) and the build turns it off. The default build is now a **quick
  profile** (RelWithDebInfo, `/O1`, debug info, 8 jobs, `out\build-quick`), with `-Release` for the optimized one,
  and the C++ is only regenerated when `config\recomp.toml`, the ELF or the recompiler changed.

## 2026-11-04 — first boot on upstream's runtime

- **Quick build timing.** Tools and generation in 2 minutes, the 425 unity batches of the runner in 15 minutes
  with 8 jobs, link in seconds (`PS2Recomp\out\build-quick\ps2xRuntime\ps2EntryRunner.exe`, 145 MB with debug
  info). A change to the override module or to a runtime source rebuilds in about a minute.
- **The game boots.** The runtime loads the ELF, applies the override, and the game initializes the SIF, loads
  its nine IOP modules from `IOP\` into the IOP emulator (`SIO2MAN`, `PADMAN`, `LIBSD`, `SDRDRV`, `MCMAN`,
  `MCSERV`, `CDVDSTM`, `CRI_ADXI`, `SNDFI`; the ADX driver prints its banner and calls `sceSdInit`), registers
  its VSync callback and then hangs with one active thread at `0x386030`.
- **Hang 1: `sceCdLayerSearchFile` (0x385F90).** The analyzer named the function; it is the SDK routine that
  `sceCdSearchFile` wraps in this SDK version. It binds the IOP server `0x80000597` (cdvdfsv's search file
  service) lazily and retries forever while `sceSifBindRpc` returns an error or leaves `client->server`
  null. Upstream has no cdvdfsv server (the IOP emulator only routes the services of loaded modules) and
  serves the file system from the files next to the ELF through its `sceCdSearchFile` stub instead, so the
  game never reached it. Fix: `"sceCdSearchFile@0x00385F90"` in the `stubs` list of `config/recomp.toml`
  (a stub entry with an address binds that function to the named runtime handler; the extra `layer` argument
  is ignored, the disc is single layer).
- **18 seconds of boot in a `malloc` search.** Before loading the IOP modules the game looks for its largest
  allocatable block: `malloc(0x1FF0000 - heap start)`, and on failure 4 bytes less, until a call succeeds
  (`0x213318`-`0x21332C`). The runtime ends the guest heap at `0x1F00000` (its RPC, TLS and boot pools sit
  above it, `Kernel/Syscalls/Helpers/State.h`), so about a quarter of a million calls fail, each one through
  the game's `sbrk` (`0x4807F0`: DI, `EndOfHeap` syscall, EI). The override module now serves `sbrk`
  natively (`replaceFunction`), with the same break pointer (`0x564294`), `errno` (through `_impure_ptr` at
  `0x563A7C`) and limit (`guestHeapLimit()`), after checking two instruction words of the original. The
  game keeps 1 MB less heap than on the console; something to remember if it ever runs out.
- **Frame counter** (`patches/0003-window-title-frame-counter.patch`): the window title shows the displayed
  frames and their rate (`PS2-Recomp | SLES_535.24 | frame 1234 | 50.0 fps`), refreshed twice a second. A
  displayed frame is a change of a `DISPFB` register (the display buffer flip), counted per output circuit
  with the busier circuit reported; the vsync tick of the scheduler was not usable because it advances with
  host time whether or not the game draws. Test in `ps2xTest` (`PS2Memory` case).
- **Runtime debug panel.** Upstream's runner opens an ImGui "Runtime Debugger" over the game (CPU registers,
  threads, kernel objects, IOP, RPC history, pad, file/CD, GS, DMA, logs, memory); `F1` hides and shows it.
  `scripts\screenshot.ps1` needed its own `POINT` struct (`System.Drawing.Point` is not visible to `Add-Type`
  without a reference).
- **Aggressive logs.** `PS2X_ENABLE_AGRESSIVE_LOGS` is on by default upstream: `[run:tick]` lines every 120
  host frames with the guest PC, the first GS packets and registers, every `sceDmaSend`. Useful while booting;
  to be turned off in the quick profile once the game renders.
- **Every build was a full build.** `scripts\build.ps1` checked out the pinned submodule and re-applied the patches on
  every run; the patched recompiler sources got new timestamps, `ps2_recomp.exe` was relinked, and since the
  generation stamp compared timestamps, the 13,588 functions were regenerated and all 428 unity batches
  recompiled (20 minutes) for a one-line override change. The script now leaves the submodule alone while
  `HEAD` is the pinned commit and the working-tree diff hashes to what was recorded after the last patch
  application (`out\.patched-state`, `-Reset` forces the checkout), and copies regenerated files into the runtime
  only when their content differs, touching the unity batches that include them (ninja does not record those
  dependencies with a localized MSVC).
- **Hang 2: the loader waits for a disc read that nothing completes.** With the search-file fix the game finds
  `FILELIST.DIR`, `WADCRC.BIN`, `GAMEDATA.WAD`-`.WAJ` and the movies (`BLITZ.SFD` and `GAUNTLET.SFD` do not
  exist on the PAL disc; the game goes on), then sits in a loop at `0x211E40`-`0x211F08` that calls `0x319CB8`
  and `sceGsSyncV(0)` every frame (`MKSM_TRACE_SYNCV=1`: one call per vsync tick, return address `0x211E58`;
  the runtime debugger shows the main thread in `WAIT/VSYNC`). The loop is a state machine over the streaming
  reader (`0x26F8F8` start, `0x26F998` poll, `0x26FA48` finish, object at `0x678710`): state 2 polls a status
  byte that the disc device layer (`0x413518`, `0x41E278`: `sceCdRead`, then `sceCdSync(1)` until done, then
  `0x41E148`) sets to 3 when the read completes. That device state machine is pumped (`0x41E638`) from the
  game's worker threads, not from the main loop.
- **The worker threads were never created.** The streaming init (`0x26F350`, the function that also registers
  the vsync callback) calls `0x414FF0`, which creates four threads (`0x414858`, `0x4148B0`, `0x4149B8`,
  `0x414AA8`; stacks `0x534510`...) with `initial_priority` = the priority `ReferThreadStatus` reports for the
  main thread, and only afterwards raises the main thread's priority. The runtime's main thread has priority 0
  and upstream's `EeScheduler::createThread` rejects priorities below 1 (`MKSM_TRACE_THREADS=1`: all four
  `CreateThread` calls return -403, `KE_ILLEGAL_PRIORITY`). On the EE kernel priorities run from 0 (highest) to
  127 and the main thread starts at 0, so the game works on hardware. `patches/0004-thread-priority.patch`
  accepts 0 in `createThread` and `changePriority` (test in the kernel tests). The vsync callback (`0x26F2A0`
  -> `0x415650`) wakes those threads with `iReferThreadStatus`/`iWakeupThread` (negative syscall numbers, which
  upstream's dispatcher handles).
- **Diagnostics in the override module** (environment variables, off by default): `MKSM_TRACE_SYNCV=1` logs the
  game's vsync wait wrapper (`0x24D050`) with the caller's return address, the vsync tick and, every 300 calls,
  the scheduler's thread list; `MKSM_TRACE_THREADS=1` logs the arguments and results of the game's
  `CreateThread`/`StartThread` wrappers. The override also makes stdout unbuffered so that `logs\run.log` is
  complete when `scripts\run.cmd` stops the game.
- **Tools.** `tools/ee_disasm.py` from the archived branch (capstone, with the names of `config/recomp.toml`)
  was used for all of the above; the generated code's `dispatchGuestBranch(rdram, ctx, 0x...u` calls give the
  static call graph (callers of a function: grep the runner sources), and the syscall wrappers of the game are
  the `addiu v1, zero, N; syscall; jr ra` triplets (negative N = interrupt-safe variant).
- **Hang 3: the main thread starves its workers.** With the threads created, the first loader pass completes and
  the game enters its resource loader (`0x3794B0`: `while ([0x755DB8] & 1) pump(0x378D08)`, no vsync wait): the
  pump polls the streaming read's status byte (lock, read, unlock: `MKSM_TRACE_CALLS` counted 155,000 polls and
  247,000 `WaitSema`/`SignalSema` pairs in 30 s) while the read itself is completed by the worker threads, which
  the vsync callback wakes every frame. On the console the workers preempt the main thread because the streaming
  init lowered it to priority 24. Here it ran at 0: the game's critical-section helpers (`0x414638` enter,
  `0x4146C0` leave) do `old = ChangeThreadPriority(self, 1)` and later `ChangeThreadPriority(self, old)`, and
  upstream's syscall returned `KE_OK` (0) instead of the previous priority, which the EE kernel returns. The
  trace showed `ChangeThreadPriority(1, 24)`, then `(1, 1)`, then `(1, 0)`. `patches/0004-thread-priority.patch`
  now also returns the previous priority (test extended).
- **Call tracer.** `MKSM_TRACE_CALLS=0xADDR,...` (up to 32 functions) logs the first eight calls of each with the
  argument registers and the caller, and a count summary every 3000 calls of the first one (`MKSM_TRACE_SUMMARY=<n>`
  for another interval); it replaces the functions in the runtime's dispatch table, so it sees every caller. With
  each summary come the six busiest callers of every traced function since the previous summary (`[mksm-calls]
  callers of 0xADDR: 0xRA xCOUNT ...`, the return addresses: the loop that calls it), the watched memory
  (`MKSM_TRACE_WATCH`), the threads (`[mksm-threads] at call <n>`) and the display registers (`[mksm-gs]`).
- **Hang 4: the EE clock falls behind the host clock.** With the priority fixed, the loader progressed (ten
  reads, the worker jobs ran in bursts) and then stalled again in the same polling loop, with the game's vsync
  counter (`0x534470`) frozen at 18 and the vsync callback never invoked (`MKSM_TRACE_CALLS` on `0x26F2A0`,
  `0x415650`, `0x414BE8`). Upstream's scheduler fires the VBlank when the EE cycle counter reaches the event's
  cycle and the host time has passed its deadline; the cycle counter only advances by the cycles accounted at
  checkpoints (8 per dispatch, 32 per loop back-edge), while the polling loop spends about 150 microseconds of
  host time per iteration in `WaitSema`/`SignalSema`. One frame of EE cycles (4.9 million) took minutes of host
  time, so no vsync, no callback, no worker wake-ups. Idle waits were fine because `waitForEvent` jumps the cycle
  counter to the deadline. `patches/0005-ee-clock-catches-up-with-host.patch`: `checkpointDue` compares the host
  clock with the next deadline's host time (every 64 checkpoints) and accounts the missing cycles when it has
  passed, so the timers and the IOP advance too; test in the interrupt tests (a guest loop sleeping 250 us per
  checkpoint receives the VBlank within a couple of host frames).
- **Where the time goes (host profile).** With the four hangs fixed the game's worker threads ran continuously
  and the main thread, the lowest priority, never got the CPU. A sampling profiler of the executor's host call
  stack (`MKSM_PROFILE=host` in the override: `SuspendThread`, `StackWalk64`, names from the quick build's PDB)
  showed where the time really went: about 90 per cent inside the IOP interpreter
  (`IopEmulator::Impl::runCycles` -> `step` -> `executeInstruction`, `IopMemory::read32`,
  `IopImportRegistry::decode`, `servicePendingDmaInterrupts`), entered from `EeScheduler::accountCycles` on every
  checkpoint; the game's own code was a few per cent. Upstream runs the IOP on the EE executor thread in lock
  step with the accounted EE cycles, one IOP cycle per eight. That is cheap while the IOP is idle (the emulator
  skips to the next wake-up), but once the game's IOP modules are busy the interpreter, at roughly ten million
  instructions per second, cannot emulate a 36 MHz IOP in real time, and patch 0005's catch-up handed it whole
  frames of cycles at once. `patches/0006-iop-emulation-budget.patch`: large cycle steps become a bounded debt
  that is run in 2048-cycle chunks while the IOP has used less than a quarter of the host time of the current
  10 ms window; beyond that the IOP falls behind instead of the EE (test: a synthetic module whose thread spins
  must not stall a half-second request). With it the main thread runs its loader loop again (0x378D08 at 2,700
  calls per second).
- **Logging was the next cost.** The following profile put `NtWriteFile` at 68 per cent: upstream's aggressive
  logs (`[gs:reg]`, `[sceDmaSend]`, `[sceSifSetDma]`, `[run:tick]`, two `std::cerr` lines per SIF transfer, 7 ms
  per `sceSifSetDma`) written unbuffered to the log files. The quick profile now configures
  `PS2X_ENABLE_AGRESSIVE_LOGS=OFF` (a full rebuild, the define is public to the runner); the regular runtime logs
  stay. The 10 Hz vsync experiment (patch 0099) was removed: the game progressed no further with it, which is
  what pointed at the IOP rather than at the frame budget.
- **Not usable:** `PS2Runtime::iopDebugSnapshot()` returned zero cycles, instructions and threads from a host
  thread while nine modules were loaded; the IOP instruction rate had to be inferred from the profile.
- **Hang 5: a 64-bit sign test compiled as 32-bit.** With the logs off the loader loop runs at full speed
  (28 million polls a minute) but its last request never completes. The WAD set's table of contents (`PWF `
  header, 8-byte entries, `0x19000000`-byte file segments) has two entry formats, told apart by bit 63 of the
  entry loaded with `ld`: `0x211B74 ld a2; bgez a2` (plain offset/size pair) versus a packed form. The recompiler
  translated `bgez` as `GPR_S32(ctx, 6) >= 0`, the sign of the low word (`0x6D400028`, positive), so the packed
  entry `6D400028 803AA002` was read as offset `0x6D400028` (file 4, WAH, at `0x09400028`) with size
  `0x803AA002`: a negative sector count, a failed device read, status 1 instead of 3, and the loader polls for
  ever. On the R5900 `blez`, `bgtz`, `bltz`, `bgez` and their likely/link forms test the whole 64-bit register
  (for a 32-bit value the result is the same, since results are sign-extended).
  `patches/0007-branch-sign-tests-64bit.patch` emits `GPR_S64` for those branches (test in the code generator
  tests). Found with `MKSM_TRACE_CALLS` on the loader's request chain and `MKSM_TRACE_WATCH` on the device and
  CD objects, then by reading the WAD header and the decode routine `0x211AF0`.
- **Crash 6: guest callbacks ran on the main thread's stack.** With patch 0007 the game got through its loader,
  and a new, intermittent failure appeared: the game thread died with "No mapping for the Unicode character
  exists in the target multi-byte code page" while loading its second IOP module. `MKSM_TRACE_STRINGS=1` on the
  module-load wrapper showed the path buffer (on the main thread's stack at `0x1FFFF20`) with garbage in its
  first eight bytes and the name cut after eight; a run with watches instead of string dumps did not crash at
  all. Upstream reserves the stacks for guest invocations (the vsync callback, interrupt handlers) from the top
  of RAM (`m_asyncCallbackStackTop = PS2_RAM_SIZE`), which is where the game's main thread keeps its stack
  (SetupThread with stack -1: sp just below `0x2000000`), so a vsync callback that fires inside a function
  overwrites that function's locals. It became visible once the vsync ran in real time (patch 0005) and the
  boot was slow enough (the string dumps) for a callback to land during the path build.
  `patches/0008-callback-stacks-below-main-stack.patch` moves the invocation stacks to `0x1F40000`-`0x1FE0000`,
  above the runtime's guest pools and below any plausible main stack (test: the IRQ handler's sp is in that
  range).
- **Crash 7: `sceDmaRecvN` was not implemented.** With patches 0007 and 0008 the game finished its loader in
  about two seconds and went on (new vsync-waiting loops at `0x271A58`, 25 frames, and `0x226EA8`), then ended
  with "Unimplemented PS2 stub called: sceDmaRecvN" from `0x43DF60`, a routine that saves the scratchpad:
  `sceDmaGetChan(8)` (fromSPR), a direct write of SADR (`sw` to `0x1000D080`) and
  `sceDmaRecvN(chan, 0x75F400, 0x400)` (0x400 quadwords, the whole 16 KB). Upstream implements the sends, not the
  receives, although its memory model already performs scratchpad transfers (`tryProcessScratchpadDma`).
  `patches/0009-dma-recv-normal.patch`: normal-mode receive (MADR, QWC, CHCR with STR, normal mode, direction
  to memory, exactly what the game's own libdma does at `0x3848B0`), test in the memory tests.
- **Background audit.** A read-only workflow (two auditors, two skeptical verifiers) was started to list, ahead
  of the crashes, the stubs the game binds that upstream leaves unimplemented or incomplete, and other 32/64-bit
  translation errors of the kind fixed by patch 0007.
- **The game runs without crashing.** With patch 0009 the game ran a full 75-second session: the vsync callback
  at the real rate (4,200 in 71 s), the scratchpad save 8,000 times, the EE thread idle 78 per cent of the time,
  every guest thread asleep between frames. A backtrace of the main thread (heuristic: stack words that follow a
  `jal`/`jalr`, printed by the override's thread dump) shows the frame loop
  `0x1DB9F8` -> ... -> `0x272DE0` -> `0x43E0F8` -> `0x4158D8`, the game's frame sync: it sets "main waiting"
  (`0x53443C`) and sleeps until worker thread 3 (`0x4148B0`) wakes it after its per-frame job. That is the
  normal steady state of a frame loop, not a hang.
- **The frame counter never counted.** The title kept saying `frame 0` because this game flips with
  `sceGsSwapDBuff`/`sceGsPutDispEnv`, which upstream implements as handlers that assign the display registers
  directly (`applyGsDispEnv`), bypassing the privileged register stores that patch 0003 hooked. Patch 0003 now
  counts at each vertical blank in the EE scheduler: a frame is a vblank at which DISPFB1 or DISPFB2 differs
  from the previous vblank, whatever wrote it (test updated).
- **The magenta screen** is upstream's placeholder when the GS backend finds no valid display (PMODE without an
  enabled circuit or an empty DISPLAY/DISPFB), not a rendering of the game. The override's call tracer now also
  prints PMODE, SMODE2, DISPFB1/2, DISPLAY1/2 and BGCOLOR with each summary (`[mksm-gs]`).
- **The display comes up, the first movie never shows.** With the frame counter fixed the title read `frame 3`:
  `sceGsResetGraph(0, 1, 3, 1)` (PAL), `sceGsSetDefDBuff(psm 0, 512 x 512)` and one `sceGsSwapDBuff`, after
  which PMODE, DISPFB and DISPLAY describe a valid 512 x 512 display and the window turns black instead of
  magenta. The main thread was then in CRI's Sofdec movie player (`0x270038`, `c:/Projects/Ps2/Cri/movie.cpp` in
  the ELF, the Midway logo): once per vsync it sleeps in the frame sync and runs one step (`0x26FEA8`); it
  created its MPEG decoder (`sceMpegCreate`, `sceMpegInit`, four `sceMpegAddCallback`) but never called
  `sceMpegGetPicture` in 1,500 steps, so no picture, no swap request (`0x4FC09C`, cleared only by the vsync
  pump `0x272E08` that calls `sceGsSwapDBuff`), and the game would stay on that movie. Movie playback (Sofdec's
  stream through the IOP, the runtime's MPEG/IPU handlers) is left for later.
- **Movie skip.** The player's loop leaves when the word at offset `0x1EC` of the player object is 1 and then
  tears the movie down as on a normal stop. The override wraps the step function to set it:
  `MKSM_SKIP_MOVIES` (default on, `MKSM_SKIP_MOVIES=0` plays the movies), logged as `[mksm] movie skipped`.
- **Missing targets.** After the skip the game tail-jumped to `0x468B50`, which had no recompiled function:
  "[guest-branch:missing-target] ... target=0x468b50". It is libmpeg's `sceMpegDelete` (`jr ra; li v0, 1`), merged
  by the analyzer into the stubbed `sceMpegInit` range. `tools/missing_targets.py` lists every direct `jal`/`j`
  whose target is neither a generated function nor a resume label of one: 76, of which 72 come from
  `sub_0049A9A0`, a "function" spanning the last megabyte of the code segment (data decoded as code), two
  only from stubbed functions whose bodies never run, and two real: `0x385BD8` (the libcdvd callback dispatch,
  merged into the stubbed `sceVu0RotTransPers` range, reached from the CD read interrupt) and `0x487890` (the
  end of the kernel init after `iSetTimerAlarm`). `config/recomp.toml` now binds `sceMpegDelete@0x00468B50` and
  declares the other two as entry points.
- **Translation audit.** A read-only audit of the recompiler for 32/64-bit and MMI errors (the workflow above)
  found, among others: `CVT.W.S` rounded to nearest (`nearbyintf`) where the EE truncates toward zero and
  saturates, so every float-to-int conversion of the game could be one off; `PABSW`/`PABSH` read `rs` (always
  0 in that encoding), so their 25 uses in the game (seven functions around `0x2A6260`-`0x2ACCA0`) always gave 0;
  `PHMADH` squared its operands and accumulated into one 64-bit value (12 uses in `0x438280`, a 32-tap
  fixed-point filter); `PEXEW` and `PEXEH` swapped adjacent pairs instead of exchanging elements 0 and 2;
  `PROT3W` rotated all four words; `MOVZ`/`MOVN` copied 128 bits. `patches/0010-mmi-fpu-semantics.patch` fixes
  them (tests in the code generator and float semantics tests). Not changed: `LQ`/`SQ` do not clear the low four
  address bits (no unaligned use found in the game), and latent errors in instructions the game does not use
  (`BLTZALL`/`BGEZALL` link, `PMTHI`/`PMFHI` widths, `PSLLVW` lanes).
- **The game renders.** With the movies skipped and `sceMpegDelete` reachable, the window title reached
  `frame 815 | 10.0 fps` after 80 seconds: the game flips its 640-wide double buffer (`DISPFB` `FBP 0`/`0x50`)
  and the host profile is dominated by the CPU GS backend (`WritePixel`, `DrawTriangle`, texture sampling with
  CLUT). The window still showed the magenta placeholder: PMODE and SMODE2 were 0, so no read circuit was on.
- **`sceGsSetDefDispEnv` left PMODE at 0.** The only code that writes the display registers is
  `sceGsPutDispEnv` (a runtime handler) from a structure filled by `sceGsSetDefDispEnv` (also a handler). The
  game's own libgraph version (`0x3831F0`) stores `pmode = 0x66` (read circuit 2) and SMODE2 from the video mode
  (2 non-interlaced, 3 interlaced in frame mode, 1 interlaced in field mode); upstream's handler only wrote DISPFB and DISPLAY,
  leaving zeros in a fresh structure. `patches/0011-gs-def-disp-env-pmode.patch` fills both (test in the GS
  tests). DISPLAY's DX/DY still ignore the video mode's base offsets (the host presentation does not use them).
- **Stub bindings need a function start.** `sceIpuSync@0x0046F700`, `sceVu0RotMatrixX@0x00385898`,
  `InitTLB@0x00487C10` and `sceMpegDelete@0x00468B50` are in the stubs list but nothing is bound: the recompiler
  applies a stub only to an existing function start, and the analyzer merged these into the previous range. An
  entry point at the same address makes the recompiler synthesize the function (or a resume label), which then
  runs the game's own code; the runtime handler is still not bound to it. `sceMpegDelete` works that way (the
  game's body is `return 1`). A recompiler change (split the range at a stub address) would be the real fix.
- **Builds were full rebuilds.** Upstream tracks a placeholder `register_functions.cpp` in the runner directory;
  the build overwrote it with the generated one, so the "pinned commit + patches" check never matched and every
  build reset the submodule, rewriting all patched files; since patch 0010 changes the runtime macros header of
  the precompiled header, every build recompiled all 425 unity batches. `scripts\build.ps1` now leaves the
  generated files out of the check and, when a reset is needed (a new or edited patch), gives the files whose
  content did not change their previous time stamps back, so only what a patch changes is rebuilt.
- **First screen (2026-11-04, 23:47).** With patch 0011 the display is on (PMODE `0x66`, SMODE2 3) and the
  window shows the game's first screen: a dialog frame with ornate gold corners on a dark blue panel and a faint
  dragon emblem in the middle, at a steady 12 frames per second (the game flips every frame it finishes; the
  quick build is CPU-bound in the GS rasterizer). The picture does not change over a minute and has no text: it
  is most likely the boot message box (memory card check) waiting for something, with the text missing. Two
  audit findings can explain the missing text and are next: the libpkt tag counts doubled by the stubbed helpers
  (2D drawing) and `sceGsExecLoadImage` uploading images eight times too far into VRAM.
- **Debug panel.** Upstream's runtime debugger now starts hidden (`patches/0012-debug-panel-starts-hidden.patch`,
  F1 shows it), so the window shows the game. No test: the panel is only built into the runner.
- **Build state check, again.** After a reset the checkout restores upstream's placeholder
  `register_functions.cpp`; with nothing to regenerate, the copy of the generated code was skipped and the runner
  was built with an empty dispatch table ("No exact recompiled function for guest PC 0x26fea8", the entry point
  missing). A reset now forces a complete copy of the generated code (the `.synced` stamp is removed).
- **Audit results (all verified by a second agent).** Confirmed and pending: libpkt double QWC (remove the five
  libpkt stubs, the game's own library is plain memory code), `sceGsExecLoadImage`/`StoreImage` DBP times 8,
  `sceGsPutDrawEnv` ignoring NLOOP (TEST_1, context 2 and the clear sprite never applied) and `sceGsSetDefClear`
  writing nothing, `sceGsSetDefDBuff` reading arguments 5-7 from the stack instead of `$t0`-`$t2` (EE ABI),
  `sceVu0RotTransPers` with the 12.4/integer modes swapped, `sceVu0InnerProduct`/`Normalize`/
  `NormalLightMatrix` using w, `rand` returning 15-bit host values instead of the game's LCG, the IOP heap
  library half stubbed (free and query do nothing), and the MPEG HLE having no data path for Sofdec (movies).
  Refuted as unreachable today: `sceSdTransToIOP` (TODO), `sceSifSendCmd`, and the unbound stub entries.

## 2026-11-05 — libgraph packets, libpkt and scratchpad DMA

- **The old port's path from this screen.** The archived NTSC port got from this same screen to the main menu with
  five fixes: the drawing environment's packet, the image upload's block address, libpkt's tag counts, scratchpad
  DMA addresses and the pad's DMA buffer (`docs/MKSM.md` of `archive/ntsc-waffle-runtime`). Each was checked again
  against upstream's current code and the PAL ELF. The PAL code is not at the NTSC addresses in most places
  (`sceGifPkCloseGifTag` at `0x384F10` instead of `0x384C60`, the movie player at `0x270038` instead of `0x26FD80`), so every address here
  was found again in the PAL code.
- **libgraph's drawing environment** (`patches/0013-gs-draw-env-packets.patch`, three tests). `sceGsPutDrawEnv`
  takes the GIF tag in front of a drawing environment and, like the game's own version, sends it with its NLOOP
  quadwords through the GIF channel; upstream read eight register pairs from the tag itself, so the tag became a
  register and TEST_1, context 2 and the clear were lost. `sceGsSwapDBuff` sends the environment the same way, the
  clear sprite included. `sceGsSetDefDBuff` takes ztest, zpsm and clear from `$t0`-`$t2` (the EE passes eight
  arguments in registers; upstream read the caller's stack), counts the clear in NLOOP (8 or 14), fills both clears
  and puts the second buffer after the first, as libgraph does. `sceGsSetDefClear` writes libgraph's six pairs
  (upstream wrote nothing). `sceGszbufaddr` takes `(psm, w, h)` from `$a0`-`$a2` and the video mode from the
  runtime: upstream read its width and height one register too far, and the video mode back from scratchpad offset
  0x100, where the game builds packets, with libgraph's layout instead of the runtime's.
- **Image uploads** (`patches/0014-gs-load-image-packet.patch`, one new test, upstream's round trip adapted).
  `sceGsSetDefLoadImage` writes libgraph's 6-quadword packet (DBP as given) and `sceGsExecLoadImage` sends it with
  the image as one GIF packet: upstream's GS parses each transfer as a whole packet, so libgraph's two transfers
  cannot be reproduced as they are. Upstream kept a private 12-byte record there and scaled its DBP by 8, which put
  the CLUTs the game uploads with `sceGsExecLoadImage` outside GS memory. (The game's texture loader, `0x269F1C`-
  `0x269FC4`, also builds such packets in its objects but never sends them: it uploads with a libpkt chain of its
  own, `0x268900`.) The store side keeps its record, with SBP no longer scaled.
- **libpkt and `rand`** (`config/recomp.toml`). The five libpkt helpers the analyzer bound to runtime handlers are
  the game's code again. The handlers rewrite the open DMA tag's QWC each time they move the packet pointer, and the
  game's own terminate (`0x384C58`, `0x385028`) adds the count when it closes the tag, so every chain they touched
  counted its quadwords twice and the DMAC read data as tags. `rand` is the game's code too: a 31-bit LCG on its
  own seed, where the handler returned 15-bit host values and ignored `srand`.
- **Scratchpad DMA addresses** (`patches/0015-dma-scratchpad-address.patch`, test in the memory tests). Bit 31 of
  a DMA address selects the scratchpad, which is what libdma's `CheckAddress` (`0x384480`) makes of `0x7xxxxxxx`;
  the game builds its text packets in the scratchpad and sends them with `sceDmaSend(gif, (pkt & 0x3FF0) |
  0x80000000)` (`0x37E820`, also `0x242D20` and `0x27D7C8`). Upstream read main memory at the offset, turned
  `0x7xxxxxxx` into `0x1xxxxxxx`, and dropped bit 63 of a tag's address. `ps2DmaAddress` (in a header of its own,
  since `ps2_memory.h` is in the runner's precompiled header) now applies to D_MADR, D_TADR, the tags and the
  recompiler's direct GIF kicks.
- **Patch 0011's wording.** Its comment and test called SMODE2 3 "interlaced field mode"; libgraph's FFMODE 1 is
  frame mode (SMODE2 FFMD set, every line read), so they now say frame mode. The values were right.
- **Full rebuild after a stub change.** Removing stubs changes the generated headers, which are in the runner's
  precompiled header, so all 425 unity batches were rebuilt (about 20 minutes). Patch changes alone rebuild only what
  they touch.
- **Result: text on screen (2026-11-05, 00:44).** Build and tests passed (461 tests, IOP tests included). A
  100-second run shows the autosave notice in the panel, the same screen the old port reached with these fixes:
  "MKSM uses an Autosave feature. Insertion of a memory card (PS2) beyond this point may cause data to be
  overwritten. Press ✕ to continue", at a steady 12 frames per second (`frame 1050 | 12.0 fps` at 90 s). The faint
  emblem the panel showed before is gone. The error log only has two failed searches for `BLITZ.SFD` and
  `GAUNTLET.SFD`, which the PAL disc does not have.
- **Review pending.** An adversarial review of patches 0013-0015 and the configuration change (one reviewer per
  patch, then a verifier) was stopped before it reported, at the end of the session; it is to be run again.
- **Next.** The notice waits for ✕. The old port's next fix was the pad's DMA buffer: the IOP's pad driver keeps
  the buffer given to `scePadPortOpen` up to date, and the game read its buttons from it. In PAL the pad layer
  (`0x273008`) opens the port with its own 64-byte-aligned object as that buffer (`0x273170`) and reads
  `scePadRead`'s copy (`0x273684`), which upstream fills; whether another reader takes the buttons from the object
  itself (in PAL `0x212808` does) is the first thing to check. Then the libvu0 handlers flagged by the audit
  (`sceVu0RotTransPers`, `sceVu0InnerProduct`, `sceVu0Normalize`, `sceVu0NormalLightMatrix`), the IOP heap library,
  movies and sound.

## 2026-11-05 (evening) — the pad, the front end, the picture, sound findings

- **Two reviews.** Read-only workflows (one reviewer per area, then a skeptical verifier) checked patches 0013-0015 and
  today's work. Confirmed and fixed below: `sceGsExecLoadImage` and other runtime handlers allocated in the heap the
  game's own malloc manages (patch 0020); `sendGifNormal` and `toDmaPhys` mapped kseg0 and uncached addresses wrongly,
  and four libgraph handlers read arguments from the stack in edge cases (patch 0021); a buffer held on screen stayed
  blended with the one before (patch 0019); the pad buffer read as every button held until the first `scePadRead`
  (patch 0016); the pad script lost overlapping presses; Esc, upstream's key for circle, also closes the window; and
  the pointer scan missed function starts after padding or tail calls. Refuted: a minimized window does not change the
  aspect (raylib pauses the loop). The claim of patch 0014 that the game sends its `sceGsLoadImage` packets itself was
  wrong: its texture loader builds them but uploads with its own libpkt chain (`0x268900`).
- **The pad's DMA buffer** (`patches/0016-pad-dma-buffer.patch`, test in the pad tests). `0x212808` reads the buttons
  and sticks straight from the pad object at `0x652200 + port * 0x700` (bytes 2-7), the buffer the game's pad layer
  (`0x273008`) gives `scePadPortOpen` (`0x273170`); its own read path takes `scePadRead`'s copy (`0x273684`). Upstream
  zeroed the buffer at open and never wrote it again, so every button looked held and no press registered.
  `scePadPortOpen` now writes a pad at rest (buttons released, sticks centred) into both 128-byte halves, and
  `scePadRead` copies its 32 bytes there, as the IOP's pad driver keeps them on the console.
- **Scripted pad** (`MKSM_PAD_SCRIPT`, override module): `<seconds>:<buttons>[:<hold>],...`, buttons joined with `+`
  (cross, circle, square, triangle, start, select, up, down, left, right, l1, l2, r1, r2, l3, r3), held 0.08 s by
  default (a longer hold repeats in the menus; the save list needs `:0.15` on Cross), tagged `[mksm-pad]`. A host thread sets the runtime's pad override for each press, which every port reads;
  a press waits until 0.1 s after the one before is released (logged as late), and the keyboard and gamepad work in
  between. Keyboard (upstream's mapping): X or Space cross, C circle, Z square, V triangle, Enter start, Tab select,
  the arrows or WASD, Q and E L1 and R1, the Shift keys L2 and R2; Esc closes the window.
- **The front end.** With `MKSM_PAD_SCRIPT=45:cross,60:cross,75:start,90:cross,105:cross,120:cross,135:cross` the game
  goes from the autosave notice to "No MKSM save data present on memory card (PS2) in MEMORY CARD slot 1. Do you wish
  to create save data and save this file now? No / Yes" (No), the title screen ("Press START button"), the brightness
  screen, the main menu (Single Player, Ko-op, Versus Mode, Load Game, Options, Kontent), the character select (Liu
  Kang and Kung Lao drawn in 3D) and "Select difficulty" (Normal, Hard).
- **Function pointers to merged code** (`tools/missing_targets.py --data-pointers`). The old port froze after the
  character select on a vtable call to `0x38C730`, a function the analyzer had merged into the one before it; PAL
  has it at the same address (pointed to from `0x567034`). The tool scans `.data` and `.rodata` (the ELF has one
  segment for code and data; a first version took instruction words for pointers) for words pointing into `.text` at
  no registered address that look like a function start: a stack frame, or just after a return or another
  unconditional jump (padding allowed); jump tables (a neighbour in the same function at no such start) are left out.
  1185 such targets are entry points in `config/recomp.toml`: most are `.eh_frame` pc_begin values, the rest vtable
  and callback entries, landing pads and a few switch cases (inside a decoded function an entry point only adds a
  resume label). The difficulty select now follows the character select.
- **The picture.** The game renders 640x256 fields (SMODE2 INT and FFMD) and puts every other field half a line lower
  in its own vertices, which a TV interleaves; shown one after the other, the picture moved a line every frame
  (`patches/0017-gs-field-blend.patch`, then `patches/0019-gs-field-weave-bilinear.patch`). The presented frame is now
  the TV picture: the displayed field and the one before it woven at twice the height, each on its own rows in the
  order that combs least, every row blended with its neighbours (PCSX2's "blend"); a buffer held on screen longer than
  a quarter of a second is shown on its own. The window scales it with bilinear filtering (nearest sampling stretched
  640x256 unevenly). `MKSM_DEINTERLACE=0` shows the fields one by one, `MKSM_FILTER=nearest` scales with nearest
  sampling.
- **Aspect** (`patches/0018-host-display-aspect.patch`). Upstream scaled the frame with square pixels (640x448 came out
  1.43:1 instead of a TV's 4:3) in a 640x448 window. The picture is now shown at a display aspect, as large as the
  resizable window allows and centred; the window opens at 960x720; 4:3 by default. `MKSM_ASPECT=<w>:<h>` (16:9...) or
  `MKSM_ASPECT=window` (follow the window) sets another, and the override keeps the game's 3D view in step: `0x4F4E08`
  holds the horizontal scale of its projection, `(4/3) / aspect`, read where the projection is set up (`0x236D70`,
  `0x24A178`; 1.0 in the ELF, the game's own setter `0x2268B0` has no caller). The game's test for its 16:9 camera
  tuning (`0x36FB20`, scale 0.75 within 0.0005; it switches a camera constant from 2.6 to 4.5) is replaced to accept
  any picture wider than about 3:2. The 2D screens are stretched.
- **No more magenta** (`patches/0022-host-no-magenta.patch`). Upstream filled the window with magenta whenever the GS
  had no frame to present (no read circuit, an empty display, a display being set up between two screens); the
  window now keeps the last picture for up to a second, then shows black.
- **Private guest heap** (`patches/0020-private-guest-heap.patch`). The runtime's own guest allocations (SIF command
  packets, GS upload packets, MPEG callback data) came from the heap `SetupHeap` names, which this game's own malloc
  manages, so they overwrote its data. `PS2Runtime::setPrivateGuestHeap` moves them for good (the override puts them at
  `0xA0000`-`0x100000`, below the ELF); `SetupHeap` then gives the game its own base and `EndOfHeap` its own end.
- **Quick profile by target** (`scripts/quick-profile.cmake`). The generated code stays at `/O1 /Ob1` (build time),
  everything else is `/O2 /Ob2`. Frame rates (window title): 20 fps on the 2D screens (12 before), 7 to 11 in the
  main menu and the character select (4 to 6 before). The host profile is still 80 to 90 per cent software GS
  (triangles, sprites, pixel writes, texture and CLUT lookups), run synchronously from the game's DMA writes, plus up
  to a third in the VU1 interpreter in 3D scenes.
- **Sound: no SPU2 at all.** An investigation workflow found that upstream PS2Recomp has no SPU2: the IOP emulator keeps
  the SPU2 registers as a plain store, fakes SPU2 DMA completion without moving data, and has no sound RAM, voices,
  ADPCM decoding, mixing or output. The only host audio path plays VAG files read through fio. The game's libsdr calls
  (`0x382C70`, `0x382D20`, `0x382DB0`) are stubbed to bookkeeping handlers (`sceSdTransToIOP` would end the game
  thread), so the game's sample uploads never reach SDRDRV.IRX; CRI ADX music streams through LIBSD's block transfers
  on the IOP. Sound needs an SPU2 in ps2xIOP (sound RAM, DMA, 48 ADPCM voices with envelopes and pitch, mixing,
  48 kHz host stream), like the archived port's native sound engine, plus un-stubbing libsdr: left for later.
- **Window title** (`patches/0023-window-title-game-name.patch`). The override names the window "MKSM | frame <n> | <fps> fps" (displayed frames and their rate, `patches/0003`).
- **BC2F/BC2T** (`patches/0024-bc2-tests-vu1-busy.patch`, test in the code generator tests; needs `-Regenerate`). The
  recompiler tested the Z flag of the VU0 STATUS register for the COP2 branch condition; on the console (and in PCSX2)
  it is VU1 busy (VPU-STAT bit 8). The game's wait-for-VU1 loop at `0x24EA10` (`sub_0024E910`) spun forever once a
  VU0 macro result had been zero, right after the movie before a stage.
- **After the difficulty select.** The game sets up a 640x512 display (PSMCT16, then PSMCT32), plays a movie (skipped
  by the override) and re-initialises its double buffer, then presents nothing more (black since patch 0022). With
  0024 the VU1 loop is gone, but every EE thread is then idle and the IOP runs about 0.1 M instructions a second.
  `MKSM_TRACE_CALLS=0x26F2A0,0x483980,0x463B30` shows `sceSifCallRpc` (`0x483980`) on the client at `0x53E0B0`
  (functions 0x2, 0x403, 0x40C, 0x422, 0x400) and the SFSV end function `0x463B30` called over and over with
  `a0=0x771740 a1=0x8000 a2=1 a3=0x770D00`: the game most likely waits for a sound request (SNDF/SFSV) to complete.
  Not solved yet.
- **Frame rate: where the time goes and what others did.** Read-only analyses (logs/profile_menu.txt): one textured,
  bilinear, palette pixel costs 31-35 out-of-line calls (about 1,500 instructions) in the CPU GS backend; the GS is
  79-82 per cent of the game thread in the menus. Exact fixes to that path (rounding, palette cache, span loops,
  sprite fast paths, a GS thread) are estimated at 13-32 fps, 22-50 with a GS thread, still bounded by the EE side
  (16-31 ms a frame). Every PS2 port found that reaches full speed replaced the software GS with a GPU path (PCSX2's
  GS, paraLLEl-GS or its own renderer) and compiled VU1 microprograms or threaded VIF1/VU1. Upstream's own draft
  (PR #285, branch `feature/performance-patch-1`) adds a paraLLEl-GS (Vulkan compute) backend behind
  `GSRasterBackend`. PAL SLES-53524 is 50 Hz only (no 60 Hz mode, no progressive scan): full speed is 50 pictures a
  second, one per field.
- **Sound** (same investigation, more detail): besides the missing SPU2, the IOP emulator starts modules with (byte
  count, buffer) instead of (argc, argv), so CRI_ADXI ignores its `sdinit=0 spucore=2` options; and the libsdr
  handlers fake their results without contacting SDRDRV.IRX, which is loaded and serves `0x80000701`.

## 2026-11-06 — the GS on the GPU (upstream's paraLLEl-GS), libgraph's display modes, the game's NTSC mode

- **Why.** The frame rate analyses of 2026-11-05 put 79-82 per cent of the game thread in the CPU GS backend in the
  menus and estimated exact CPU fixes at 13-32 fps (22-50 with a GS thread). Every PS2 port found at full speed draws
  the GS on the GPU. Upstream's own draft (PR #285, branch `feature/performance-patch-1`, commits e27a658 and 06ce0c8)
  adds a paraLLEl-GS backend (Arntzen Software's Vulkan compute GS, LGPLv3) behind `GSRasterBackend`. A design workflow
  (the integration with patches 0001-0024, the library and its threading, the build and the presentation, then a
  planner) checked the work while it was done; its corrections are folded in below.
- **libgraph's display modes** (`patches/0025-gs-libgraph-display-modes.patch`, test "libgraph's PAL display modes:
  SMODE1, DISPLAY in clocks and lines, a field's height"). paraLLEl-GS models the CRTC: it takes the video mode from
  SMODE1 (CMOD PAL 3 or NTSC 2, LC 32), which nothing set ("Unknown video format", no picture), and reads DISPLAY in
  output clocks and raster lines, where the stubs wrote framebuffer pixels (a 640x256 field would have come out
  160x128, off screen). From upstream's branch: `configureGsCrt` (SMODE2 and SMODE1 for a video mode) in `GsSetCrt` and
  in the `sceGsResetGraph` handler, which now sets the display registers directly (its GIF packet used
  privileged-register numbers only the CPU frontend understood; to a raw backend 0x41 and 0x42 are SCISSOR_2 and
  ALPHA_1); and libgraph's DISPLAY (`makeLibgraphDisplay`, upstream's `makeDefaultGsDispEnv`): for this game in PAL
  DX 656, DY 72, MAGH 3, DW 2559, DH 511. The CPU backend now shows half of DH's lines per field in interlaced frame
  mode, so it still presents 640x256.
- **The GPU backend** (`patches/0026-parallel-gs-backend.patch`, test "a raw-command GS backend gets the GIF packets
  with their PATH and its pictures are not woven again"). Upstream's `gs_parallel_backend.cpp` and its frontend hooks: a
  backend that `UsesRawCommands()` gets every GIF packet with its PATH (the GIF arbiter passes it along) and every
  register write, and the frontend decodes nothing itself. Changes from upstream, marked `// MKSM:`:
  - no OpenGL interop: upstream shares the frames with the window's OpenGL context (`gs_gl_interop.cpp`); the first
    run here crashed in AMD's OpenGL driver (Application event 1000, `atio6axx.dll`, 0xc0000005, 17:36:07, about 12 s
    in). The backend owns its Vulkan device and copies each picture into host memory, and the host shows it as it
    shows the CPU backend's (aspect, filter, hold-then-black unchanged; the window's texture grows to the picture);
  - one scanout per field, on the EE thread, at the start of the vertical blank before CSR.FIELD and the game's
    display buffer change (`GS::vblank`), into a ring of three host-visible buffers: upstream scanned out from the
    host loop, which skips and repeats fields, and the first port of it scanned out after the field changed, so each
    picture had the other field's parity;
  - the picture: the fields come raw and the frontend weaves them as on the CPU backend (patch 0019), each scanned
    field with the one just before it (the backend hands both over with their numbers, parities and display buffers,
    so a field the host's refresh skipped is still woven in, and the weave knows each field by the buffer it showed,
    not by the buffer on screen when the host looks), in the order of the field's parity, learned from the combing
    and swapped only after 8 decisive contrary pairs in a row (moving pictures swapped it now and then: the picture
    shook from time to time). paraLLEl-GS's own options stay available: `PS2X_GS_SSAA` super-samples, and with 4
    samples or more `PS2X_GS_PROGRESSIVE=1` gives its field-aware progressive scanout at twice the resolution
    (`PS2X_GS_FIELD_PHASE=flip` for the other field order); a first try of it as the default shook (the field
    parity of this game is not the scheduler's) and, read with the CPU backend's row stride, came out doubled side by
    side (the frontend now reads a packed picture with its own stride);
  - the scanout ends in paraLLEl-GS's own READ_ONLY layout, moved to TRANSFER_SRC for the copy (the interlaced and
    high-resolution paths never reached the TRANSFER_SRC upstream asked for); CRTC offsets off (libgraph's PAL origin
    against paraLLEl-GS's moved the picture 5 pixels left);
  - FINISH no longer drains the GPU on the game thread; 8 Granite frame contexts (each flush waited for the GPU with
    2); a VIF1 DIRECT image continued in the next VIF packet goes on without the IMAGE tag the CPU frontend needs
    (`PS2Memory::setGifPathsStateful`); VU1's XGKICK fallback passes PATH1; `PS2X_GS_PARALLEL` is a private definition
    (switching backends does not rebuild the generated runner). `PS2X_GS_BACKEND=cpu` keeps the CPU backend, as does a
    failure to create the GPU one.
- **AMD's Vulkan driver crash.** Every GPU run crashed after one to two minutes in `amdvlk64.dll` (0xC0000005, at the
  same offset 0x2323076 at 18:06:55 and 18:36:30). `MKSM_CRASH_TRACE=1` (diagnostic of patch 0026, `[gs-crash]` lines:
  the faulting thread's stack, symbolized from the runner's PDB) showed a null read in `vkCreateComputePipelines`,
  compiling paraLLEl-GS's sampler-feedback compute pipeline (`GSRenderer::dispatch_texture_analysis`, from a draw of
  `sceGsPutDrawEnv`'s packet). Sampler feedback (texture analysis) is new in the paraLLEl-GS commit upstream pins and
  optional; the backend turns it off (`DebugMode::disable_sampler_feedback`).
- **Measurements** (quick build, NTSC mode, GPU backend, `MKSM_PAD_SCRIPT=45:cross,60:cross,75:start,90:cross,
  105:cross,120:cross,135:cross`, 240 s): 60 fps on every screen up to the difficulty select, the 3D character select
  included (20 fps on the 2D screens and 7-11 in the 3D menus with the CPU backend); dips at screen changes while
  paraLLEl-GS compiles its pipelines on first use ("Stalled compile", 30-230 ms each). Bursts of twelve window captures
  30-70 ms apart (scratchpad `burst.ps1`, `shifts.py`): no vertical jump between any two captures on the autosave
  notice, the memory card prompt, the brightness screen, the character select and the main menu; the static screens
  identical capture to capture. The user confirms: no shaking, good frame rate. No crash in 240 s with sampler
  feedback off (the two runs before crashed at 66 s and 135 s).
- **Tall frames** (patch 0026). The splash at boot (512x448 PSMCT32, PMODE 0x8007: both read circuits blended) and the
  loading screens (512x448 PSMCT16) are whole frames shown in interlaced frame mode with DISPLAY DH 895: the game's
  own libgraph (`sceGsSetDefDispEnv`, `0x3831F0`, still in the ELF) computes DH as `2h - 1` in interlaced frame mode
  (the stub matches it), so a 448-line frame asks for a 448-line field, which no NTSC field holds; paraLLEl-GS, a CRTC
  model, showed its top half stretched and cut at the bottom (the CPU backend shows the whole frame). The backend scans
  such a frame (field taller than 240 lines in NTSC, 288 in PAL) out as the progressive frame it is: field mode, half
  of DH. Verified with captures: the memory card prompt kept on screen while the title loads and the stage loading
  screen ("LOADING" and its bar) fill the 4:3 picture; no vertical jump in the bursts. `MKSM_TRACE_DISPLAY=1`
  (override module, diagnostic) prints the display registers whenever they change (`[mksm-display]`, decoded).
- **Still wrong.** After the difficulty select the stage loads (the loading screen and its bar now show right) and
  the game then stops presenting (the stall of 2026-11-05): the display stays on the 16-bit loading frame at FBP 0,
  which the stage's textures overwrite, so the GPU backend shows VRAM garbage where the CPU backend showed black.
  `MKSM_TRACE_THREADS_EVERY=5` (override module, diagnostic: from a host thread, the EE threads, the IOP's progress and
  diagnostics, the display registers): from about 15 s after the difficulty select the IOP executes nothing at all
  (`[mksm-iop] instructions +0`, the cycle count frozen; 44-45 M instructions per 5 s before), while the EE main thread
  stays Running at `0x47FFB8`, the return of the `ChangeThreadPriority` syscall wrapper (`0x47FFB0`, syscall 0x29): a
  yield loop, while every IOP thread waits. A sound wait was the first suspect (the IOP has no SPU2) and it was
  wrong: the CPU backend gets past this point (0.6 fps, the stage's letterboxed opening shot at 330 s), so the stall
  belongs to the GPU path. It was the VIF1 stream going out of step, see 2026-11-11.
- **PAL's 50 Hz** (`patches/0027-pal-vblank-rate.patch`, test "the vertical blank comes at the video mode's rate"). The
  EE scheduler gave every game NTSC's 60 Hz vertical blank; this PAL game's vblank-paced logic would have run a fifth
  too fast at full speed. The period now follows SMODE1: 20 ms for PAL.
- **The game's NTSC mode, 60 Hz** (override module, default; `MKSM_VIDEO=pal` keeps the disc's PAL mode). The PAL
  disc keeps the NTSC build's code: the display set-up (`sub_00274030`) picks video mode 3 (PAL) or 2 (NTSC) from a PAL
  flag at `0x4E5CAC`, which some 180 places read and the boot function sets to 1 (`addiu $v0, $zero, 1; sw $v0,
  0x5CAC($fp)` at `0x2132D8`). The override clears the flag right after that store, in the call that follows it
  (`sub_00476C38` from `0x2132E4`), so the game runs in its NTSC mode: sceGsResetGraph in mode 2, 640x224 fields,
  60 Hz vertical blank (patch 0027), the game's own NTSC timing.
- **Build.** `scripts\build.ps1` keeps one paraLLEl-GS checkout in `PS2Recomp\out\parallel-gs` at the commit
  `cmake\ParallelGS.cmake` pins, with only Granite, volk and the Vulkan headers (216 MB; FetchContent would clone every
  nested submodule, 1.4 GB per build tree, some paths beyond MAX_PATH), and hands it to FetchContent. The library builds
  in about 12 s.

## 2026-11-11 — the 3D stage: VIF1 DIRECT data, VU0 macro flags, SQRT.S, and where the time goes

- **The stage froze on the GPU backend: PATH2 out of step** (`patches/0028-vif1-direct-data.patch`). A temporary trace
  in the GPU backend (the register writes no game sends, with the GIF path and tag they came in) showed PATH2 packets
  of 189,104 and 276,976 bytes whose "GIF tags" were pixel data (`B1E2FB7F271D41BD B7D2DDE212D2DB34`), then
  paraLLEl-GS executing them (`Unexpected Z format: 15`, `Unrecognized FIFO readback PSM: 21`) until the game stopped
  presenting. A second trace in the VIF1 interpreter (commands cut by the end of a transfer, unknown VIF codes) found
  the cause in upstream's image continuation: after a `DIRECT` whose GIF IMAGE packet is not finished, the interpreter
  sent the next qwords of the VIF stream to PATH2 as that image's data, without looking for a VIF code. That dates
  from before the DMA tag's upper half was transferred (TTE); now that it is, the game's texture upload (a `CNT` tag
  with `DIRECT`, the GS set-up and the IMAGE tag, then a `REF` tag to the pixels with `NOP` and `DIRECT n` in its upper
  half) had those two codes sent as the image's first 8 bytes and the image's last 8 bytes read as VIF codes: random
  commands, among them `DIRECT`s of thousands of qwords. With the patch the qwords after a complete `DIRECT` are VIF
  codes again; only a `DIRECT` cut by the end of a transfer continues in the next one (`m_vif1PendingDirectQwc`), sent
  as it is to a GS that keeps each path's state and with an IMAGE tag of its own to the CPU frontend. Tests: "VIF1
  DIRECT cut by the end of a transfer continues in the next one", "VIF1 DMA texture upload with the IMAGE tag in one
  DIRECT and the pixels in the next", "stateful GIF paths get VIF1 DIRECT data as it is"; upstream's two tests that
  fed raw image qwords after a complete `DIRECT` now put the `DIRECT` code the hardware needs before them. Four of
  these five tests fail without the patch. **Verified in the game:** the scripted run reaches the first level's opening cutscene on
  the GPU backend, with none of the errors above.
- **Then a call through a null pointer, 280 frames into the cutscene: VF0 and the MAC flags**
  (`patches/0029-vu0-macro-vf0-flags.patch`; a recompiler patch, the build regenerates the game's code). `[guest-branch:missing-target]
  kind=IndirectCall op=JALR source=0x20a5dc target=0x0`: `sub_0020A590` grows a Havok `hkArray` through the memory
  manager at `*0x5B2310` (`0xB0A880`), whose vtable pointer (+0x20) read `0xFFFFFFFF`. `MKSM_TRACE_CALLS=0x3A2E08,
  0x20A590` with `MKSM_TRACE_WATCH=*0x5B2310:16` showed that object moved up by one word between two summaries, and 2,000
  pair insertions in a row from one caller (`0x3A06A8`, in `sub_0039FC90`, the broad phase's AABB update). That routine
  quantizes each AABB with `vmax.xyz vf, vf, vf0`, `vmini`, `vftoi0` and then moves the endpoint down its sorted axis
  while `value < previous`; the array starts with a sentinel of value 0, so a negative value never stops and every
  4-byte endpoint (and everything below the array) moves up one slot. The value was negative because VF0 was not
  (0, 0, 0, 1): Havok compares vectors with `vsub.xyzw vf0, a, b`, four `vnop`s and `cfc2 $t, $vi17` (the MAC flags;
  26 functions in `0x38D000-0x3D6000`), and the recompiler (a) wrote the difference into VF0, hardwired on the
  machine, and (b) never set the MAC or status flags in macro mode, so every such comparison read a constant. The
  patch restores VF0 after any macro instruction that names it as its destination (`LQC2` into it is dropped) and sets
  the flags of the arithmetic instructions (ADD, SUB, MUL, MADD, MSUB with their broadcast, Q, I and ACC forms,
  OPMULA, OPMSUB) from the whole result: zero and sign per lane in the hardware's layout, the lanes outside the
  destination mask clear, status zero/sign and their sticky bits; overflow and underflow stay clear because the
  results are already saturated. The update is left out where the next arithmetic instruction overwrites the flags
  before anything can read them (a straight line with no `cfc2` from `$vi16`/`$vi17`, no micro program, no branch):
  1,195 of the game's 6,318 macro arithmetic instructions keep it. Tests in the code generator and float semantics
  suites (VF0, both function tables instruction by instruction, the liveness rule, the flag layout). **Verified in
  the game:** no null call; the cutscene ends and the level's HUD ("EXP: 0", "LIU KANG", the bars) appears.
- **The camera was wrong: SQRT.S took the wrong register** (`patches/0030-fpu-sqrt-operand.patch`). With the two
  fixes above the level drew, but from inside the scenery and without the characters.
  On the EE `SQRT.S fd, ft` has its operand in the ft field (`COP1 | S | ft | 00000 | fd | 000100`); the translator read
  fs, as on other MIPS processors. All 90 `SQRT.S` of the game have fs = 0 (46 are `sqrt.s $fN, $f12`), so 75 of
  them returned the root of `$f0`: every length and distance outside the 15 lucky ones. Test "SQRT.S takes its
  operand from ft". **Verified in the game:** the opening cutscene shows the "Goro's Lair" title over the courtyard
  and then Liu Kang, Kung Lao and Raiden framed as the scene intends.
- **Where the time goes in 3D.** The cutscene runs at 2-8 fps. `MKSM_PROFILE=host` there: 81 per cent of the game
  thread inside `VU1Interpreter::run` (`commitReadyPipelines` alone 27-29 per cent, then the pair scheduling, the
  operand normalisation and the exact FMAC results), about 7.5 per cent in the IOP, the rest in the game's code, the
  GS submission and the scheduler. A temporary counter around the VU1 launches (not in a patch) measured 2,200-2,800
  launches and 3.3-4.2 million VU1 cycles a second, 180-200 ns of host time a cycle: upstream's VU1 is a cycle-exact
  model of the pipelines (register writes queued with their latencies, per-lane scalar arithmetic with operand and
  result normalisation), far from the 20 million cycles a second 60 fps would need here.
- **The game's VU1 code.** Three programs, each a whole 16 KB image in the ELF uploaded to VU1 address 0: `0x49BB70`
  (front end, 1,392 pairs before the next one starts), `0x49E6F0` (gameplay, 1,936), `0x4A2370` (the cutscenes', 1,937);
  the 330-pair VU0 program is the VIF packet at `0x49A9D0`. They are transforms (`MULA`/`MADDA`/`MADD` by broadcast,
  `DIV` and `MULq`, `FTOI4`, `MAX`/`MINI` clamps), loads and stores, integer loops and `XGKICK`; the gameplay program
  reads no flags at all, the cutscene one uses `CLIP` with `FCAND` (29), `FMAND` (3), the EFU (`ESADD`, `ERLENG`, `MFP`)
  and `JALR`/`JR`.
- **Audit of the VU0 macro and FPU translation.** A read-only workflow (one auditor for COP2 macro mode, one for
  COP1, each followed by a verifier told to refute every finding against PCSX2's interpreter, a second source and the
  hardware rows of ps2autotests) confirmed 22 differences from the hardware, `SQRT.S` among them. Fixed the same day:
  - `patches/0031-vu0-macro-divider-ftoi-clip-max.patch`. `VDIV`, `VSQRT` and `VRSQRT` computed `fs / ft` with 0 for
    a zero divisor, `sqrt(max(0, ft))` and `1 / sqrt(ft)` (the numerator ignored, 0 for a zero or negative operand).
    They now follow the VU divider as the runtime's own VU interpreter does in micro mode (`ps2_vu0_div`,
    `ps2_vu0_sqrt`, `ps2_vu0_rsqrt`): the largest number for a zero divisor, the root of the magnitude, the invalid
    and division-by-zero status flags. `VFTOI` saturates positive values to `0x7FFFFFFF` (`cvttps2dq` gives
    `0x80000000` for both signs). `VCLIPw` compares the bit patterns with |w| (a negative w set every flag). `VMAX` and
    `VMINI` compare the bit patterns as sign and magnitude (`maxps`/`minps` return their second operand for any
    pattern the host reads as a NaN, which is what a saturated result is). A new context (a started thread, an
    interrupt handler's or a callback's) has VF0 = (0, 0, 0, 1) like the main one; it was all zeros, harmless until
    `VRSQRT` and `VDIV` read their `vf0w` numerator. In this ELF the two `VRSQRT` with another numerator (`0x2B5CC0`,
    `0x2B5FD0`, sphere push-out loops) and eight of the fourteen `VCLIPw` sit in functions nothing references, so the
    visible effect is on degenerate inputs (w = 0, a slightly negative `1 - sin^2`, saturated colours).
  - `patches/0032-fpu-compare-abs.patch`. `C.EQ`, `C.LT` and `C.LE` (4,305 sites) were host compares, false for every
    pattern the host reads as a NaN. Since upstream clamps results, `x / 0` and an overflow give `0x7FFFFFFF`, such a
    pattern: `div.s` followed by a range check (about 60 places, `0x151F3C` after `tanf` for one) kept the huge value
    where the console clamps it, and the 52 `c.eq.s fN, fN` self-tests were false for such a value. The compares now order sign and magnitude
    with exponent 255 as an ordinary exponent and exponent 0 as zero (`ps2_fcmp_key`; the verifier's model matches
    all 160 compare rows of ps2autotests). `ABS.S` clears the sign bit only (`fabsf` went through a double in the
    quick profile and set a mantissa bit of such patterns).
  - Tests for both in the float semantics and code generator suites; 488 of 489 pass (the one failure, "VU0 macro
    mappings cover all S1/S2 enums", reads a header by a relative path and fails outside its own folder).
    **Verified in the game:** the menus and the cutscene run as before (same picture, no new message in the log).
- **Confirmed by the audit and left as they are** (none is reached by this game in a way that shows, or the fix costs
  speed for one unit in the last place): the EE and the VU truncate where the host rounds to nearest (ADD, SUB, MUL
  and int-to-float; the real adder also drops the low bits of the smaller operand, PCSX2's `FPU_ADD_SUB`), so about
  20 per cent of the sums and half of the products differ by one unit in the last place; a `MADD.S` whose product
  overflows; an operand with exponent 0 and mantissa bits in ADD/SUB/MUL; `MAX.S`/`MIN.S` (unused); FCR31's fixed
  bits and flags (`CFC1` unused); `CTC2` to FBRST with a reset bit; the VU0 memory instructions, the R register
  instructions, `VCALLMSR` and VI0 as a destination (all unused).
- **Next.** (1) The frame rate in 3D: translate the three VU1 programs ahead of time, from the user's own ELF at build
  time, with upstream's exact VU1 as the fallback and as the reference the translation is checked against (30,000
  launches of the cutscene were captured for that); then profile again (the VIF unpack, the GS submission and the
  game's own code are next in line). (2) Gameplay after the opening cutscene has not been seen since the camera fix:
  the cutscene takes minutes at this speed and Start does not skip it. (3) Sound: the archived SPU2 and libsd engine
  is ported to upstream's IOP in a worktree (SPU2 core, libsd by ordinal; unit tests and a harness with the game's
  own IRX modules pass); the host audio output and the IRX argument fix remain. The user put it after the 3D work.

## 2026-11-11 (later) — VU1 ahead-of-time translation: the foundation (branch `vu1-native`)

First step of item (1) of "Next" above. Nothing is translated yet and nothing changes in the game: this is the ground
the translation will stand on, all of it outside `scripts\build.cmd` for now. `tools/vu1gen/PROGRESS.md` has the
commands, the full tables and the notes for the steps that follow.

- **Four images, not three** (`config/vu1_images.txt`). The uploader always sends 16 KB from the address it is given,
  and a fourth address is uploaded by EE `0x22B2D8`: `0x49BAE0`, a 17-pair routine followed by the front-end program
  shifted by 0x90 bytes (never launched in the captures). The cutscene program's own code is 1,932 pairs; the 1,937
  above counted the five pairs of a VIF packet that follows it. The list holds 36 MSCAL entry points and the one
  target of the cutscene program's indirect calls (`0x30E0`). The hash the captures are named by is 64-bit FNV-1a
  with the offset basis `1469598103934665603` (the standard basis without its last digit).
- **The generator's decoder is the interpreter's** (`tools/vu1gen/src/vu_decode.*`). Its listing of all 8,192 pairs
  of the four images, usage tables included, equals the Python reference of the study byte for byte; and against
  `VU1Interpreter::decodeInstructionPair` itself (reached without a patch) it agrees on 97.5 million pairs: every
  upper word, every word of the lower-1 group, every register field of the other lower opcodes, 20 million random
  pairs.
- **A build tree of its own** (`tools/vu1gen/devbuild.cmd`): configured from a patched PS2Recomp with the quick
  profile's arguments plus `-DCMAKE_PROJECT_PS2Runtime_INCLUDE=tools/vu1gen/cmake/ps2recomp.cmake`, which adds the
  targets without a patch. The interpreter's compile commands there equal those of `out\build-quick` token for token.
- **The interpreter as the oracle** (`vu1difftest`). It replays the 30,000 captured launches on a `PS2Memory` and `GS`
  fixture, with the PATH1 packets taken by the GIF callback. **Verified:** the state after a launch equals the input
  of the next record in 11,964 of 11,997 consecutive pairs (front end 3,999 of 3,999, gameplay 3,994, cutscenes
  3,971), every field and the cycle count included; in the 33 others the captured clock shows that another program's
  launch ran in between. No captured launch starts with `ebit`, `haltAfterDelaySlot` or `branchPending` set. Entering
  the interpreter with `execute(startPC = state.pc)` for an MSCNT gives what `resume()` gives on all 17,942 captured
  MSCNT launches (state, data memory, packets, `mac`, `status`, cycles), 5,830 of them against a `resume()` on the
  very interpreter that ran the launch before: a translated launch can therefore be followed by an interpreted
  MSCNT entered that way.
- **The runtime interface of the translated programs** (`tools/vu1gen/runtime/`): the packets of a launch are copied
  at each XGKICK into a list and submitted after it; the packet walk equals the interpreter's transfer on 20,000
  random packets (tag chains of every format, 4,448 that wrap at 16 KB, 455 of exactly 64 KB, 2,324 that both
  refuse). `vu1nRun` sets MXCSR for the launch and puts the caller's back.
- **What the interpreter costs** (host time of `execute()` alone, quick-profile build, idle machine, best of three
  runs of each captured launch, no GS work): 255 us a launch and 207 ns a VU cycle on average. Front end `MSCAL 0`:
  489 us (1,613 cycles, 131 packets a launch). Gameplay MSCNT: 240-353 us (192-206 ns a cycle, three packets a
  launch). Cutscene MSCNT: 152-426 us (135-181 ns a cycle, one packet). The init launches (MSCAL, 10-25 cycles):
  3-5 us. The same measurement during another build was up to four times slower on the short launches.
- **What a launch executes.** Stepped one pair a call (which gives the same result as the launch run at once, in all
  30,000 launches), the interpreter executes 1,036 pairs a launch on average (gameplay MSCNT 1,040-1,500, cutscene
  MSCNT 650-1,920, front end 1,612): the rest of the 1,232 cycles are stalls and the flush of the XGKICK transfer.
  That is 246 ns of host time for each executed pair. The captured launches execute 50 distinct pairs of the
  front-end program, 664 of the gameplay program and 795 of the cutscene program (of 1,388, 1,930 and 1,924
  reachable ones): the rest has to be reached by constructed launches before the translation can be trusted there.
- **A packet can be copied at its XGKICK.** The interpreter transfers a packet two cycles a qword while the program
  goes on, so a later store could still change it. In the same stepped run the packet was also read whole from data
  memory at each XGKICK, as translated code will do: for all 731,100 XGKICKs of the captured launches (696,996 in
  the front end's sprite routine, 24,243 gameplay, 9,861 cutscene) it is byte for byte the packet the interpreter
  sent.
- **Next.** Control flow from the entry points, the timing exploration that resolves each Q, P, MAC and clip read,
  emission, the arithmetic helpers, then the comparison of every captured launch with the interpreter.

## 2026-11-11 (night) — the VU1 programs run translated; where the frame time goes now; the 3D picture

Item (1) of "Next" above is done: the game's VU1 microcode runs as C++ generated at build time, checked against
upstream's interpreter launch by launch, in the tests and in the game. `tools/vu1gen/PROGRESS.md` has the design, the
commands and the full tables; this section records what was verified and what the game shows now.

- **The translator** (`tools/vu1gen`). A port of the study's timing exploration (`src/vu_flow.*`) explores every
  launch start of the four images and resolves each Q, P, MAC and clip read to a count of producers in flight (its
  counts equal the study's table: Q reads 51/55, 46/15, 72/30; MFP 9/5; FMAND 1/2; FCAND 29; fixed stalls 37/89/105);
  the emitter (`src/vu_emit.*`) writes one C++ function per entry point (one function per image took MSVC up to 583 s a
  unit and left the gameplay program slow); `runtime/vu1n.h` has the arithmetic twice: the interpreter's code lane by
  lane (the reference), and SSE4.1 under the interpreter's own MXCSR (round toward zero, no flush to zero) that is
  exact by construction, with the reference taking the product-sum lanes it must (a nonzero product below 2^-79, a
  product or result at or above 2^127). Every entry of the front-end, gameplay and cutscene programs is translated
  (26, 36, 42).
- **Verified against the interpreter outside the game** (`vu1difftest`): the 30,000 captured launches, 0 mismatches,
  with the fast and with the reference arithmetic (state, the 16 KB of data memory, the PATH1 packets); 60,000
  synthetic launches (captured states with their float words changed, every handled entry), 0 mismatches, which raise
  the executed pairs from 50 / 664 / 795 to 927 / 1,873 / 1,616 of the 1,388 / 1,930 / 1,924 reachable ones; the fast
  helpers against the reference on 20 million fuzzed vectors per operation, 0 mismatches. Each check was shown to fail
  when it should (a swapped Q choice: 9,623 of 12,166 cutscene launches differ; the exact-lane detection switched
  off: 227,206 fuzz mismatches).
- **Reviewed.** Four independent reviewers compared the lower instructions, the pair order and control flow, the
  timing exploration and the fast arithmetic with the interpreter's sources (reports in
  `D:\Projects\Recomps\mksm-vu1-build\review\`): no wrong result for any operand values or path of the game's
  programs. Closed from their notes: a MAC read from before the launch is refused (no program has one); a JR is
  followed only through the link register of its own launch (the generated code did not change); the glue reports a
  dropped XGKICK packet; the fast arithmetic's argument is now the complete one, with the cases that pin its bounds
  as tests (2^-79 is tight: at 2^-80 one MADD lane would give +0 for -0). Left as documented differences: a launch
  that passes the interpreter's 65536-cycle budget runs to its end in the translation, and `mac` / `status` of
  `VU1State` are not kept across translated launches (nothing the game runs can observe either).
- **In the game** (`src/vu1_runtime.cpp`). The override module replaces the VIF1 MSCAL / MSCNT callbacks (no upstream
  patch); `scripts\build.cmd` passes `tools/vu1gen/cmake/ps2recomp.cmake` and the ELF to the runtime's configure
  step, the images are translated during the build into `out\build-quick\generated-vu1` and linked into the runner
  as their own library. The first build with it recompiled all 425 unity batches (the runner got an include
  directory); later builds take about a minute. `MKSM_VU1=0` runs upstream's interpreter, `MKSM_VU1=verify` runs the
  interpreter and compares the translation on a copy at every launch, `MKSM_VU1=verify:<n>` runs the translation and
  has a second interpreter check one launch in n on a copy (`[mksm-vu1]` lines; `MKSM_VU1_DUMP=<folder>` writes the
  launches that differ in the capture format; `MKSM_VU1_STATS=1` prints the counts every 10 s in the normal mode).
  **Verified:** `verify`, 240 s through the menus into the first level: 346,246 launches, 0 differ, none left to the
  interpreter; `verify:20` at full speed, 115 s: 70,677 launches checked, 0 differ; `verify:1`, 124 s: 0 differ.
- **Speed.** The opening cutscene of Goro's Lair plays at 30 to 36 frames a second and drops to 20 when the
  characters are on screen; gameplay after it (now reached) stays near 20. It was 2 to 8, and 4 with the characters.
  The game makes 18,000 to 30,000 launches a second there, about 3 us each. The frame rate sits on divisors of 60
  because the game flips at a vertical blank; its animation keeps real time down to about 15 frames a second and
  slows below that (the interpreter's run needed 50 s of wall time for what the translated run plays in 23 s).
- **Scripted pad, tighter.** With the menus at 60 frames a second:
  `MKSM_PAD_SCRIPT=6:cross,9:cross,16.5:start,19.5:cross,22.5:cross,26:cross,29.5:cross` reaches the level's loading
  at 30 s and the cutscene at 42 s (150 s with the 15 s spacing). The autosave notice is up 5 s after start and every
  screen follows its press within 2.5 s, except the legal screen before "Press START button", which loads for about
  5 s.
- **The 3D picture has artifacts, and they are not the translation's.** In the cutscene and in gameplay the
  characters are right, but the environment shows blocky stair-stepped areas, hard white wedges and light shafts as
  solid slabs. The cutscene advances mostly per frame, so captures of two runs have to be compared at the same frame
  count, not at the same second: about 110 frames into the scene the interpreter (`MKSM_VU1=0`) shows the same white
  wedge and the same broken left side as the translated run (the picture was only "right" in the first seconds, which
  is all anybody saw at 4 to 8 frames a second). `MKSM_GS_DUMP=<file>` with `MKSM_GS_DUMP_TICKS=<a>:<b>`
  (`src/trace_gs_dump.cpp`) records the GIF packets of a range of vertical blanks, and `tools/gs_dump.py` lists the
  uploads and the draw batches with their state. **First look at the opening shot** (ticks 2706-2709, not analysed
  further): the scene is drawn into FBP 0x46 with the depth buffer at 0x8C (about 90 batches of textured strips,
  88 uploads of 911 KB in a frame), and then comes a post-processing chain: the depth buffer read as a Z24 texture
  (TBP 0x1180) into FBP 0x12C at 320x128; frame buffers with a Z24 pixel format (FBP 0x12C and 0x14C); a sprite that
  writes colour into FBP 0x8C, the depth buffer's own memory; thirteen 320x128 sprites into FBP 0x8C that sample
  TBP 0x08C0 (the scene) and TBP 0x1180 (the very buffer they draw into), each shifted by a few pixels, blended
  `Cs*FIX+Cd`: an iterated blur with the render target as its own texture; and 64x64 textures drawn as sprites
  thousands of pixels wide with FBMSK 0xFF000000. Stair-steps and hard-edged bright areas are what that chain would
  give if it is not rendered as on the console. **Not verified which step fails**; the candidates are in "Next".
- **Where the game thread's time goes now** (`MKSM_PROFILE=host`, which now lists 70 leaf and 60 inclusive entries;
  3D scene with characters, about 20 frames a second, the thread 93 per cent busy; inclusive shares): the VIF1
  transfer of a frame 37 per cent, of which paraLLEl-GS's work on the PATH1 packets is 19 (state and texture updates
  per batch, flushes; 15 inside the Vulkan driver), the translated VU1 code 11 and the VIF unpack 5; the IOP
  emulation 23 (it uses the whole allowance of patch 0006 all the time, so IOP code is spinning: probably the sound
  modules without an SPU2, to be measured again with the sound work); VU0 microprograms through the interpreter 10
  (`PS2Runtime::executeVU0Microprogram`); clock queries (`steady_clock::now`, 4.5), heap allocation and release
  (about 5: a vector per GIF packet, a 1.8 MB buffer per DMA chain) and scheduler bookkeeping; the rest is the game's
  own code, spread over hundreds of functions at the quick profile's `/O1`. A frame's VIF1 chain is about 111,000
  quadwords (1.8 MB): 1 MB of texture data in 68 uploads through DIRECT, 770 KB of vertex data, 563 launches; the
  game sends such a chain about 37 times a second in the opening shot. No MSKPATH3 is used.
- **One crash seen.** With `PS2X_GS_BACKEND=cpu` (and the translated VU1, the 15 s pad script) the game stopped during
  the level's loading with `[guest-branch:missing-target] ... target=0x1dfd520 ... trace=0x414638 -> 0x480010 ->
  0x47ffb0 -> 0x414ca0 -> ...` (a jump into data from the job system). One occurrence, not investigated; the GPU
  backend has not shown it in any run.
- **Sound** was taken up again in its own worktree (`D:/Projects/Recomps/ps2recomp-snd`, notes in
  `D:/Projects/Recomps/snd-notes/PROGRESS.md`): the SPU2 core and the libsd HLE are moved onto patches 0001-0032 and
  IOP modules are started with argc and argv (three commits there, each with tests). The host audio output is half
  written and not committed. Still to do: the output, an offline render to a WAV file as a proof, the patch files
  (from 0040 up) with the configuration change, and a test in the game.
- **Next.** (1) The 3D picture: find which step of the post-processing chain differs. Check how paraLLEl-GS, as the
  backend configures it (`DebugMode::disable_sampler_feedback`), treats a texture that is the current render target,
  a FRAME with a Z pixel format, and the depth buffer sampled as a texture; a capture of the same frame from another
  GS (PCSX2's software renderer from a GS dump, or upstream's CPU backend once its crash is understood) tells whether
  the stream or the backend is at fault. (2) The frame rate: a GS thread (the packets queued to a worker that owns the
  backend) takes about a fifth of the game thread; the IOP share after the sound work; VU0 microprograms through the
  translator; fewer clock queries and allocations; the release profile for the game's own code. (3) A pacing option
  that does not wait for the next vertical blank when a frame is late (the frame rate then stops snapping to 30 and
  20): the vertical blank is real time here and the game's animation follows it, so the display swap must be made
  when the frame is ready instead; needs the game's swap protocol (frame sync `0x4158D8`, vsync callback `0x26F2A0`,
  swap request `0x4FC09C`). (4) Sound: finish the output, make the patches and test in the game. (5) Smaller: a
  run-time check of the XGKICK assumption (a store that can still reach the packet being transferred hands the launch
  back to the interpreter from a snapshot), the software backend's loading crash, the audit leftovers above.

## 2026-11-12 — the 3D artifacts are in the stream: the vertex colours of a mesh's later chunks

The artifacts of the 3D environment were followed from the screen back to the data. They are not made by the GS
backend, by its mipmapping, by the post-processing passes or by the VU1 translation: the vertex colours the GS
receives are wrong, and they are wrong already when the VU1 program starts. Cause not fixed yet; the lead and the
next step are at the end.

- **Tools.** `tools/gs_dump.py` got `--mip` (TEX1's LCM, MXL, L and K, the level of detail the batch's Q range
  selects, the MIPTBP levels, the range of S/Q and T/Q), `--verts B` (every vertex of a batch), `--textures <folder>`
  (a model of the GS memory follows the uploads and writes each batch's texture, every mipmap level, as a PNG) and
  `--targets <folder>` (the buffers drawn into, as the backend holds them, at each memory record).
  `MKSM_GS_DUMP_VRAM=<n>` (`src/trace_gs_dump.cpp`) adds those memory records to a dump: the 4 MB of GS memory before
  the first packet and after every n packets (through `GS::refreshDisplaySnapshot`, no runtime patch). A dump of
  vertical blanks 3000 to 3100 with n = 30 is 2.9 GB (696 records over seven frames).
- **Not the post-processing.** The memory records of one frame show the scene buffer (640x224, FBP 0x000 in that
  frame, 0x046 in the next) with the artifacts before the first post-processing batch is drawn: flat, hard-edged
  patches on walls and floor, the light shaft as an opaque wedge. The chain after it (the depth buffer copied to
  FBP 0x12C, the blur into FBP 0x8C) only blurs that picture. The lead of 2026-11-11 is closed.
- **Not the textures.** `--textures` decodes all 32 textures of a frame from the stream, mipmap levels included: they
  are right (the game uploads its 4-bit textures of 128 pixels and more as 32-bit images of half the size, which the
  memory model reproduces). Texture coordinates, positions and Q are sane as well: a wall batch has S/Q and T/Q in
  0..1 with about one texel a pixel; 29 of a frame's 12,622 triangles are wider than the screen (those looked at lie
  outside it). No PRIM has FIX set and PRMODECONT is 1.
- **Not the mipmapping.** The environment's textures are trilinear (MMIN 5, MXL 2, L 0, K -12.5 for most, also
  -17.19, -12.94, -10.94), Q is about 1e-4, so the level of detail is 0 to 1, and paraLLEl-GS computes it as the GS
  does (`ubershader.comp`: `ldexp(-log2(|q|), L + 4) + K`). With level 0 forced (`hacks.disable_mipmaps`, through a
  temporary switch that is not kept) the picture is the same with cleaner edges. The textures that are not mipmapped
  are the characters' and the sprites': the correlation that started this was a coincidence of which meshes they are.
- **The colours in the stream.** In the environment batches, vertices that share a position carry different colours
  in 85 to 95 per cent of the shared positions (a wall batch: 485 of 504), with a spread of 20 to 30 on values around
  40; in the sprite batches none do. Giving vertex i the colour of vertex i + k restores nothing for k from -9 to 9
  (of the pairs with the same position and texture coordinate, 2 to 15 per cent have equal colours at every shift).
  The alpha bytes are from the same rows (128 for most, 64, 0, 5 to 41 for the effects), so a light shaft drawn with
  another mesh's alpha comes out opaque.
- **Where the colours come from.** The cutscene program's environment routine (entry 0xB40, continuations at 0xBA8)
  reads at TOP a header, the GIF tag (NLOOP, registers ST RGBAQ XYZF2) and two rows a vertex (position as integers
  with the ADC flag in w, S and T in 4.12) and builds the packet at TOP + 196 with three rows a vertex. It writes the
  STQ and XYZF2 rows only. The RGBAQ rows are written by the VIF: the baked colours are unpacked straight into the
  packet (8-bit vectors, every third row) and never pass through VU1 code. (The routine can call a subroutine through
  vi14 before the XGKICK; not examined.)
- **The last test: the colours are wrong before VU1 runs.** In the launches captured on 2026-11-11
  (`logs/vu1cap`, cutscene program, 3,400 launches of that routine), the groups of vertices with the same position and
  texture coordinate whose colour rows differ at the start of the launch: 1 per cent for the chunk started by MSCAL
  (38 of 3,204), 29 for the first continuation (MSCNT), 70 for the second, 79 to 88 after that. Unrelated data gives
  about 80 (the same rows of the other half of the double buffer: 82). The buffer halves alternate as they should
  (TOP 24 and 524) and the positions are in the right half. Read one launch later, from the next launch's memory, a
  continuation's colour rows differ in 30 per cent of the groups instead of 60; two launches later in 43.
- **Hypothesis, not verified.** The game's VIF1 stream counts on VU1 running beside the VIF: data unpacked after an
  MSCNT (here part of a chunk's colours) lands in the packet while the program that MSCNT started is still
  transforming, long before its XGKICK. The runtime runs a launch to its end inside the MSCAL or MSCNT command (the
  interpreter and the translation alike), so the packet leaves with the colours of an older chunk. The first chunk of
  a mesh would be right because all its data precedes the MSCAL. PCSX2 queues a microprogram at MSCAL / MSCNT and
  runs it when the VIF next needs VU1 (from memory: `vifExecQueue`; to be read in its source before relying on it).
- **Next.** (1) A trace of the VIF1 commands of one mesh (`MKSM_TRACE_VIF1`: for UNPACK the address, FLG, USN, NUM,
  the format, CL / WL and the mask; BASE, OFFSET, ITOP, MSCAL, MSCNT, MSCALF, FLUSH) to see the order of the colour
  UNPACK and the MSCNT. (2) If it is as supposed: MSCAL / MSCNT only record the start (pc, TOP, ITOP), and the launch
  runs when the VIF reaches the next MSCAL, MSCNT, MSCALF, FLUSH, FLUSHE, FLUSHA or the end of the transfer; a patch
  to upstream's VIF1 with a test, and the glue (`src/vu1_runtime.cpp`) follows. (3) The check: the colour groups of a
  new GS dump (0 per cent, as the sprites), then the picture.
- **Seen on the way.** Upstream's interpreter lets a second EFU instruction start at the issue of the first plus its
  latency minus 1 (`m_efuResourceReady`); PCSX2's interpreter, from memory, waits the whole latency. Only the
  cutscene program uses the EFU (8 ESADD, 6 ERLENG, 14 MFP); not examined further. A PCSX2 installation is on this
  machine (`D:\Games\Emulators\pcsx2`), which could give a GS dump of the same scene as a reference; not used (it
  must run from a copy in portable mode, so that the user's settings and memory cards are not touched).
- **Scripts of this investigation** (outside the repository, `D:\Projects\Recomps\vu1-study\artifacts-2026-11-12`):
  `cap_rows.py` (a captured launch's data memory as rows), `cap_colors.py`, `cap_colors2.py`, `cap_colors3.py` (the
  counts above), `color_consistency.py`, `color_shift.py`, `tri_stats.py` (the same on a GS dump),
  `run_capture.sh` with `capture_run.ps1` (a timed run with the scripted pad and window captures).
- **Frame rate**: unchanged today (30 to 36 in the opening shot, 20 with the characters).
- **Sound** is on its own branch, `sound` (worktree `D:\Projects\Recomps\mksm-snd`, from `vu1-native` at `7a22f41`):
  patches 0040 to 0045 (the IOP's SPU2 core, the libsd HLE, module arguments, the SPU2 paced by a sound sink, the
  output on the audio device, `look_ctype_table`), the configuration change (the game's libsdr recompiled instead of
  stubbed) and its own section of this log. Its notes (`D:\Projects\Recomps\snd-notes\PROGRESS.md`) report the test
  suites passing (`ps2x_tests` 500 of 500) and an offline render of 2.5 s through the game's own IOP modules. **It has
  not been run in the game and is not merged**: that is the next step for sound (`scripts\build.cmd -Regenerate
  -Tests`, then a run), and merging it will meet this section in `docs/MKSM.md` and the edits of `AGENTS.md`.

## 2026-12-04 — the 3D artifacts are fixed: a VU1 program runs beside the VIF (patch 0033)

The hypothesis of 2026-11-12 is confirmed and fixed.

- **The stream.** `MKSM_VIF1_DUMP` (a temporary runtime patch, not kept) recorded the VIF1 data of two vertical
  blanks in the opening shot, and `tools/vif1_dump.py --launches` (new) lists the UNPACKs between launches. Every
  continuation chunk of the environment routine is unpacked to TOPS (positions V4-32 + V4-16), started by MSCNT, and
  only after that MSCNT come its colours: an UNPACK V4-8, CL 3 / WL 1, absolute address TOP + 201, straight into the
  RGBAQ rows of the packet the program sends at its XGKICK. On the console the program runs beside the VIF and the
  colours land long before the XGKICK; upstream's runtime ran the program to its end inside the MSCNT command, so the
  packet left with the colours of an older chunk. The game puts a FLUSH before almost every DIRECT and MPG.
- **The fix** (`patches/0033-vif1-vu1-runs-beside-vif.patch`, upstream's VIF1 interpreter): MSCAL, MSCALF and MSCNT
  record the launch (pc, TOP, ITOP); it runs at the next command that waits for VU1 (MSCAL, MSCALF, MSCNT, FLUSHE,
  FLUSH, FLUSHA, MPG) or at the end of the transfer. The callbacks are the same, so `src/vu1_runtime.cpp` and its
  modes did not change. Test: "a VU1 program started by MSCNT sees the data the VIF unpacks after it, up to a FLUSH"
  (`ps2x_tests` 490 of 490 in `ps2recomp-pgs`). A DIRECT that follows an MSCNT without a FLUSH now reaches the GS
  before that program's XGKICK, as on the console.
- **Verified:** screenshots of the opening shot and of the scene with the characters at the same points as before:
  the walls, the floor and the light shafts are shaded smoothly; the flat hard-edged patches and the opaque wedge are
  gone. A few small jagged edges remain along the floor's border in the character scene (not examined). Frame rate
  unchanged (37 in the opening shot, 21 with the characters). The VU1 translation's verify modes were not re-run
  (they compare two runs of the same launch and do not depend on when it starts).
- **Also:** `scripts\build.cmd` asks vswhere for an installation with the CMake component (a Visual Studio 2026
  Community without it had become the latest and the build stopped at "cmake is not recognized").

## 2026-11-12 — sound: an SPU2 in the IOP, libsd, the output to the audio device (branch `sound`; not run in the game)

Patches 0040 to 0045 and a configuration change, made in a PS2Recomp worktree of its own (`ps2recomp-snd`, one commit a
patch on top of 0001-0032) and tested there. **The game was not run with them**: everything below that is called
verified was verified by unit tests, by generating the game's code, and by an offline render with the game's IOP
modules; the list of what is not verified is at the end.

- **`patches/0040-iop-spu2-core.patch`** (`ps2xIOP/src/emulator/core/iop_spu2.*`). A sound unit with no register file:
  2 MB of sound RAM, two cores of 24 ADPCM voices (decoding and ADSR after psx-spx and PCSX2, 4.12 pitch with linear
  interpolation, KON/KOFF/ENDX/NAX, loop flags), the VMIX dry mix, the master volumes, and for each core the input a
  block transfer feeds (a two-block FIFO filled one block ahead of playback, as on the hardware, so a half of the
  driver's ring is complete when its last block has been fetched). Not modelled: reverb (its parameters are stored),
  noise, pitch modulation, volume sweeps (the target is applied at once), the gaussian interpolation, IRQA, the
  digital output. Tests: `ps2_iop_spu2_tests` (9 cases), now also run by `scripts\build.cmd -Tests`.
- **`patches/0041-iop-libsd-hle.patch`** (`ps2xIOP/src/emulator/imports/iop_libsd.*`). The sound drivers reach the
  hardware only through LIBSD.IRX's exports, whose table is the same in every build, so each `libsd` import is
  answered natively by ordinal with the arguments, results and error codes of LIBSD.IRX's own functions (init,
  parameters, switches, addresses, core attributes, voice and block transfers with their status, the transfer and
  SPU2 interrupt handlers, the effect area); LIBSD.IRX still loads, and the ordinals without a native form
  (`sceSdNote2Pitch`, `sceSdProcBatch`...) run its code, logged once each (`[IOP] libsd #n ... has no native form`).
  A transfer's interrupt handler is called with (channel, argument) when the transfer completes. `MKSM_TRACE_LIBSD=1`
  logs the first 256 calls, the first 64 transfer interrupts and a count per ordinal every 5 s of IOP time
  (`[mksm-libsd]`). The debug panel's IOP page has an `spu2` row (frames, interrupts, active voices, fallbacks...).
- **`patches/0042-iop-module-argv.patch`** and **`patches/0045-iop-ctype-table.patch`**: why CRI's driver ignored
  its options. The game loads `CRI_ADXI.IRX` with the argument block `sdinit=0\0spucore=2\0`. (1) The emulator called
  a module's start function with (byte count, block) where the IOP kernel's modload passes (argc, argv): argv[0] the
  module's path (`LBF` for a module loaded from a buffer), one pointer per string of the block, then a null pointer.
  (2) With a proper argv the options were still not taken: the driver (`0x18C`) accepts a number only after
  `look_ctype_table` (sysclib #8) says its first character is a digit, and upstream returned 0 for every character.
  Left at its default the driver's main thread calls `sceSdInit(SD_INIT_COLD)`, which resets the sound unit the game
  set up through SDRDRV before. Seen in the offline render: before 0045 the driver prints "sceSdInit(SD_INIT_COLD)
  call.", after it "sceSdInit Call = %d" at its start and no cold init. SDRDRV reads its own options the same way.
- **The SPU2's clock and the output** (`patches/0043-iop-spu2-sound-sink.patch`, `patches/0044-spu2-audio-output.patch`).
  The emulated IOP's clock cannot feed an audio device: it gets its cycles from the EE's accounting, in bursts (one
  step of up to a vertical blank after an idle wait, the catch-up steps of patch 0005), loses what exceeds 20 ms of
  debt or its quarter of the host time (patch 0006), and runs RPC servers outside those grants. A sound unit that
  makes one frame every 768 of those cycles (which is what 0040 and 0041 do on their own, and what the unit tests use)
  would have to be resampled or cut to fit the device. Instead the SPU2 is paced by its output: `PS2Spu2Output`
  (`ps2xRuntime/include/runtime/ps2_spu2_output.h`) is a ring of stereo frames with one writer (the thread that runs
  the IOP) and one reader (the device's callback) and no lock, kept at a level of 60 ms (`PS2X_AUDIO_LATENCY=<ms>`,
  10 to 500); at the IOP's service points (a scheduler pass or a libsd call, not more often than every 2048 IOP
  cycles) the SPU2 mixes exactly what the ring is short of that level. So the sound unit advances as fast as the
  device plays, 48,000 frames for each second of the device's own clock, with nothing resampled or dropped, and the
  block-transfer interrupts follow the same clock because they are raised by the frames. The callback (a 48 kHz
  stereo raylib stream, started after `InitAudioDevice`) only copies frames out. While no device reads (none exists,
  `PS2X_AUDIO=0`, or it has not asked for 250 ms) the host's steady clock drains the ring at 48,000 frames a second,
  so the drivers see the same sound unit with or without a device. When the IOP thread is away longer than the ring
  covers, the device gets silence, entered and left with a 64-frame ramp, and the missed time is not made up: the
  sound unit stood still and goes on where it was.
- **The wait after a transfer interrupt.** Mixing a burst must not read a half of the driver's ring before the driver
  has refilled it. CRI's driver refills from a thread: its transfer handler (`0x59E0`) only signals a semaphore, the
  thread (`0x5530`, priority 39) wakes, asks `sceSdBlockTransStatus` which half the DMA is on, hands the other half's
  chunks back to its stream (`0x5298`) and calls the routine that copies PCM into them (`0x1D18`). On the console that
  is a matter of a few thousand IOP cycles, and the DMA comes back to that half only after the other one has been
  fetched (1,280 frames later with the 1,024-frame halves the archived port saw). Here the SPU2 stops mixing when a
  block-transfer handler has been called and goes on when no IOP thread is ready any more (the refill has run), or
  after 3 ms of IOP time if the IOP never goes idle. A test stream driver built the same way (handler, semaphore,
  refill thread) plays a counting signal through twelve rings in order when the output asks for all of it at once,
  and plays blocks twice when the wait is taken out.
- **Diagnostics of the output**: `MKSM_TRACE_AUDIO=1` logs every 5 s the frames mixed, played, discarded (host
  clock), missing (silence the device got), the gaps and the ring's lowest and highest level (`[mksm-audio]`);
  `MKSM_AUDIO_WAV=<file>` records what the SPU2 mixed as a WAV file (valid at any moment; the gaps' silence is not in
  it). At start the log says `[audio] SPU2 output: 48 kHz stereo, 60 ms buffered`, or why there is no stream.
- **libsdr is the game's code again** (`config/recomp.toml`; the build regenerates). `sceSdRemoteInit` (`0x382C70`),
  `sceSdTransToIOP` (`0x382D20`) and `sceSdRemote` (`0x382DB0`) leave the stubs list and are entry points named
  `mksm_libsdr_*` (a function named after a runtime handler is stubbed whatever the list says). The path their code
  takes: `sceSifBindRpc(client 0x757640, 0x80000701)` and `sceSifCallRpc` are the runtime's (`Kernel/Syscalls/RPC.cpp`)
  and end in `IopSubsystem::handleRpc`, which asks the emulator's registered servers first: the 0x40-byte send
  buffer is copied into SDRDRV's, its server function (`0x588`) runs on the IOP with (command, buffer, size), calls
  libsd by import, and its result is copied back (the command is the RPC function number, `0x8000` init, `0x8010`
  set parameter, `0x80D0` voice transfer...; the arguments are words 1 and up, the result word 0). `sceSdTransToIOP`
  uses the syscalls SifSetDma (the runtime copies EE memory into IOP RAM at once) and SifDmaStat (done). Verified by
  generating the code with the old and the new configuration (outside the repository): 13,596 files each, five
  differ (the three functions are translated code instead of calls of `ps2_stubs::sceSd*`, the stubs header, the
  registration), and `tools/missing_targets.py` reports the same single target (`0x46F700`) for both. The game calls
  its libsdr at 17 places: the boot (`0x21352C`: `sceSdRemoteInit`, a cold `rSdInit`, the four master volumes at
  `0x3FFF`), the MMIX of both cores read and set (`0x2722F0` to `0x272338`), and the sample uploads (`0x463C6C`,
  `0x463D64`, `0x4648B4`, `0x464A60`, `0x464C28` with `rSdVoiceTrans` and its status; `0x464678` and `0x4649A8` with
  `sceSdTransToIOP`). The commands are `0x8000`, `0x8010`, `0x8020`, `0x80D0` and `0x80F0` only, which SDRDRV passes
  to libsd ordinals 4, 5, 6, 17 and 19, all answered natively. SNDF's and CRI's own libsd imports are all answered
  natively too (SNDF: 4 to 9, 11, 17, 19 and 23, the effect attributes, which are stored and not mixed).
- **Verified.** In the worktree, on patches 0001-0045: `ps2x_tests` 500 of 500 (run from the PS2Recomp folder; 11 of
  them are new: module arguments, the ctype flags, libsd by ordinal, eight of the output ring, its pacing with and
  without a device, the gap ramps and the IOP's SPU2 making 48,000 frames a host second at a ninth and at twice the
  IOP clock), `ps2_iop_spu2_tests` 9 of 9, `ps2_iop_emulator_tests` (nine sound cases), `ps2_iop_import_tests`,
  `ps2_iop_compatibility_tests` 18 of 18, `ps2_iop_import_version_tests` 6 of 6. The module-argument test and the
  refill test were seen to fail without their fix. The 38 patches apply in name order with
  `git apply --ignore-whitespace` on `e563698` and give the worktree's tree exactly.
- **An offline render with the game's modules** (a program kept outside the repository; nothing of the game is in
  it or in its output). `LIBSD.IRX`, `SDRDRV.IRX`, `CRI_ADXI.IRX` (with the game's arguments) and `SNDFI.IRX` load into
  the IOP emulator (start results 0, 2, 2, 2; five threads, four RPC servers), the output ring is the SPU2's sink on a
  clock of the program's, and a stand-in device reads 48 frames a millisecond. SDRDRV is called as the game's libsdr
  calls it (22 RPCs, all served by the module, none by upstream's HLE libsd service): `rSdInit`, the master volumes
  (read back `0x3FFF`), a synthetic looping ADPCM block uploaded with `rSdVoiceTrans` and keyed on with
  `rSdSetAddr`/`rSdSetParam`/`rSdSetSwitch`, then a looping `rSdBlockTrans` of a PCM sine. The 2.5 s WAV file has
  silence, then the voice (peak 7168, RMS 4948, 1714.4 Hz for an expected 1714.3; its first frame 60.0 ms after the
  key-on, the ring's level), silence after the key-off, the streamed sine (peak 8000, RMS 5656, 750.0 Hz) and silence
  after the stop; 122,880 frames mixed, 120,000 played, no gap. The IOP was idle through it: 134,318 instructions in
  92.5 million cycles with the four sound modules loaded.
- **The device side, silently.** A second program outside the repository makes the runtime's raylib calls
  (`InitAudioDevice`, a 48 kHz 16-bit stereo stream whose callback reads the ring) with the master volume at 0 and a
  loop that writes what the ring is short of every millisecond. On the development machine the device asks for 480
  frames at a time (10 ms), 301 times in 3 s (48,000 frames a second within one callback), the ring stays between
  2,400 and 2,880 frames, no gap; a 300 ms pause of the writer gives one gap of 11,520 frames (the pause less the 60 ms
  the ring held); the stream stops and unloads cleanly.
- **Not verified, because the game was not run.** (1) Sound heard from the game: `PS2Runtime`'s own start and stop of
  the stream have only been compiled. (2) The game's libsdr reaching SDRDRV in the game (the sample uploads of
  `0x463BF8` and `0x464238`, the boot's `rSdInit`). (3) Music: CRI's stream needs the game's EE side (it decodes the
  ADX data and hands the PCM to the IOP module, which serves RPC `0x90000200`; the module's PSM thread refills the
  block transfer); only the module's start and the refill mechanism with a test driver are covered. (4) SNDF's
  voices and its 200 Hz tick. (5) Whether the IOP still uses its whole time allowance (23 % of the game thread on
  2026-11-11; possibly LIBSD.IRX's own code waiting on registers that were a plain store, which the drivers no longer
  reach): to be measured again. (6) The sound at low frame rates: a pause of the game thread of more than 60 ms
  between two checkpoints is a gap. (7) The movies' sound (Sofdec) is another path.
- **Open risks.** An early libsdr call made before SDRDRV's thread has registered its server would be answered by
  upstream's HLE libsd service without an error (in the render the server was there 20 ms after the load;
  `MKSM_TRACE_LIBSD=1` shows whether the calls arrive: `#4 sceSdInit` for the game's `rSdInit`). The SPU2's mixing
  counts in the IOP's quarter of the host time (patch 0006), and while that allowance is used up the SPU2 is not
  served for up to 7.5 ms. If IOP code spins, the IOP never goes idle and every transfer interrupt costs 3 ms of IOP
  time before mixing goes on. `sceSdBlockTrans` in read mode is refused; reverb is not mixed. With `spucore=2` CRI's
  driver starts a block transfer on both cores (`0x1FD8`: the loop over its two streams), with one handler and one
  refill thread for the two; the SPU2 mixes both inputs, but two transfers side by side are not covered by a test
  yet (each core's input is tested on its own). The driver can also switch core 1 to the digital output and silence
  its AVOL (`0x5D6C`); neither is modelled (core 0 always passes through core 1).
- **To test in the game.** `scripts\build.cmd -Regenerate -Tests`, then a run with the pad script of 2026-11-05:
  the menu music, the announcer and the select sounds are what the archived port had (its notes of 2026-10-28 and
  2026-11-03). `MKSM_TRACE_AUDIO=1` tells an underrun (missing, gaps) from a driver problem, `MKSM_AUDIO_WAV` keeps
  the sound for inspection, `MKSM_TRACE_LIBSD=1` shows what the drivers ask of the sound unit.

## 2026-12-05 — the frame rate: release profile, the IOP's spin, sound merged, the GS on its own thread

Measured in the first level with the scripted pad, one game instance, frames counted from the window title between
captures five seconds apart (the scene with the characters is from about 60 s on).

- **Release profile.** The release link never finished (3.5 h, 6.7 GB): CMake's `INTERPROCEDURAL_OPTIMIZATION_RELEASE`
  added `/GL` and `/LTCG` back although `PS2X_ENABLE_LTO=OFF`; `patches/0002` now drops it too (the link takes
  seconds). The release build is not faster than the quick one (26 fps in the opening shot against 30, 21 with the
  characters, as before): the game's own code is not where the time goes.
- **The IOP spin.** A temporary trace of the IOP (instructions by thread and 64-byte block, host time, idle cycles;
  not committed) showed one thread of `CRI_ADXI.IRX` (the ADX music decoder, entry `+0x5530`) running 7 million
  instructions a second, the IOP never idle, and the thread taking whatever budget patch 0006 gives it (70 M
  instructions in 10 s at a quarter of the host time, 3.8 M at 1/64). Its loop waits on a semaphore (thsemap 8, created
  with count 0, max 1) that the transfer interrupt handler it installs with `sceSdSetTransIntrHandler` (libsd 26,
  handler `+0x59E0`) signals: it streams to the SPU2 with a looping `sceSdBlockTrans`. Upstream's IOP completes an SPU2
  DMA after 2 cycles a word whatever the mode, so the half-buffer interrupts came about 380 times faster than the
  48 kHz playback that paces them on the console. Holding the IOP to 1/16 of each window lifted the scene with the
  characters from 21 to 31-37 fps.
- **Sound merged.** The branch `sound` (patches 0040-0045) paces those interrupts from the SPU2's own output, so it is
  merged into `vu1-native` (conflicts only in `AGENTS.md` and this log, both sides kept). All tests pass. In the game:
  the IOP is now idle most of the time (33.5 of 36.8 M cycles a second), the decoder runs 1.4 M instructions a second,
  the output runs at 48 kHz without gaps or underruns (`MKSM_TRACE_AUDIO=1`: missing=0 gaps=0 overflowed=0), and a
  recording (`MKSM_AUDIO_WAV`) follows the game: menu sounds, menu music, silence while the level loads, the level.
  **Not yet verified by ear** (two clips were handed to the user). The frame rate did not move (20 fps: three vertical
  blanks).
- **Patch 0046: the EE hands its cycles to the IOP in batches.** The host profile still gave the IOP 30 % of the game
  thread, less than half of it executing instructions: every checkpoint ran the IOP for a few cycles and paid for its
  scheduler (two walks of the thread map), timers, interrupts and clock reads. `PS2Runtime::advanceIopEeCycles` now
  gathers 8192 EE cycles (1024 IOP cycles, about 28 us) and hands them over in one go, and before every RPC and SIF
  transfer. A first version inside the IOP broke the IOP's own exact-cycle tests; in the runtime only the SIF test,
  which accounted 80 cycles, needed a batch. The scene with the characters: 20 to 20-29 fps; audio unchanged.
- **Patch 0047: the GS on its own thread**, as PCSX2's MTGS. `CreateThreadedGSBackend` wraps paraLLEl-GS's backend:
  the game thread queues GIF packets, register writes, flushes and vertical blanks, with copies of their data, in a
  64 MB single-producer ring that a worker runs in order; readbacks, VRAM access, reset and initialisation wait until
  the worker has run everything before them; Present and the debug queries go straight to the backend (it locks
  itself). `PS2X_GS_THREAD=0` turns it off. Tests with a recording backend (order, copies, the worker's thread, a
  readback drains the ring, a packet too large for the ring). In the game: the opening shot 41-60 fps, the scene with
  the characters **30-34 fps**, the picture as before (captures at 50 and 75 s).
- **Where the game thread's time went before the GS thread** (host profile, scene with characters, inclusive): GS
  work 19 %, IOP 18.6 % (now mostly executing instructions, about 50 ns each), VU0 microprograms through the
  interpreter 11.9 %, `_NLG_Return2` 9 % (the C runtime's unwind helper: not understood), translated VU1 8 %.
- **Next.** 60 fps needs the frame from about 30 ms to 16.7 ms: VU0 microprograms translated like VU1's
  (`tools/vu1gen`), VU1 on its own thread (PCSX2's MTVU; the deferred launch of patch 0033 makes it possible), a
  faster IOP interpreter, what `_NLG_Return2` really is. Then the pacing option, and tests of heavier scenes once
  60 fps is reached (the user's request).

## 2026-12-05 - cloud run: Linux test build

- Task 1 of `docs/CLOUD_TASKS.md`. `scripts/linux-tests.sh` builds and runs PS2Recomp's tests on Linux with the CPU GS
  backend, no apt packages (raylib's X11 requirement bypassed with GLFW's null platform, FFmpeg built from source,
  `-msse4.1`). Recipe and reasons in `docs/CLOUD_TASKS.md`.
- Measured: all 47 patches apply; configure 45 s, build about 2.5 min (2 cores) plus 4 min for FFmpeg once. IOP suites
  pass; `ps2x_tests` 503/504 (run from `PS2Recomp/`; elsewhere a second, relative-path test fails).
- The one Linux-only failure is the FTOI test: GCC folds `cvttps2dq` of constants differently from the CPU (test
  artifact, verified with a `volatile` input). Nothing in the game changed; no patch added.

## 2026-12-05 (later) - sound scratching: interrupts disabled on the EE and the IOP (patches 0048, 0049)

- **How it was measured.** The menu music is a CRI ADX stream in `GAMEDATA.WAG` (at 0x11900800; 48 kHz stereo,
  ADX version 4). Decoded to a reference WAV and compared with `MKSM_AUDIO_WAV` recordings of the port window by
  window (alignment by correlation, least-squares gain, residual): the left channel is bit-exact with the decode;
  the scratches are the right channel slipping by whole ADX frames or ring laps against the left (song position
  jumps of +-8192 samples and smaller), with a click at each slip.
- **The path.** The EE decodes the ADX into two 16 KB PCM rings in EE RAM (L 0xA5DBC0, R 0xA61C80) and DMAs them to
  two IOP rings (L 0x12E880, R 0x132980) through CRI's SJ ring objects (per channel transfer objects at 0x557B20,
  stride 0x40, transfer step 0x431A78). A server (0x431DE8 -> 0x41F238) exchanges a 0x880-byte mailbox with
  `CRI_ADXI.IRX` each frame (EE 0x41EE58, IOP 0x125440); the IOP's refill thread (0x5530, priority 39) hands back the
  played part of each ring 0x200 bytes at a time, left and right alternately. ADXPS2's lock (0x4270A0/0x427100)
  raises the caller to priority 1 and resumes a busy thread at priority 8 instead of disabling interrupts.
- **Patch 0048: the EE honours DI.** Interrupt-like invocations (interrupt handlers, alarms, GS, RPC and SIF command
  callbacks) were run at checkpoints even while the running thread had interrupts disabled, and the time slice could
  switch threads there too. Now they wait until `cop0_status` has EIE set again (EI), and no time-slice switch happens
  while it is clear. Tests: an interrupt raised after DI waits for EI; no time-slice switch while interrupts are
  disabled (a peer of the same priority does not run during DI and runs after EI).
- **Patch 0049: IOP critical sections.** Code between `CpuSuspendIntr` and `CpuResumeIntr` was cut by the IOP
  scheduler's slice end, interrupt handlers, callbacks and RPC servers. `runCpu` no longer stops on an event while
  interrupts are suspended, and `runCycles` lets a thread that is inside such a section run on (64 cycles at a time,
  at most 16384 cycles) before anything else. CRI_ADXI updates both rings' counters inside one. Test
  (`ps2xIOP/tests`): a thread writes two markers inside a critical section with a spin between them; a higher
  priority thread that wakes in the middle must see the second one (without the fix it saw "2 1").
- **Tried, no effect, dropped:** running the RPC server only after the IOP's ready threads of higher priority (a
  draft 0050); a round-robin among EE threads of equal priority.
- **Verified:** in a paced recording of the menu, the click events in the comparison window went from 3 to 0
  (`snd-notes/click_check.py`, same window, same pad script); no frame rate change (A/B in the 3D scene, within the
  noise: 38/30/28/29 with, 38/30/29/20 without); the game reaches the first level's cutscene with the right picture;
  `ps2x_tests` 506/506 and the IOP suites pass.
- **Not solved:** the IOP still reports the right ring's free space 0x340 or 0xC0 bytes short of the left's for long
  stretches (seen in the SIF DMA destinations: the right transfer ends where the left does not), and from time to
  time the right channel lags by a ring lap (once at 25 s in a 40 s recording). The EE side runs on one thread and is
  ruled out; the cause is in CRI_ADXI's IOP-side accounting (the refill at IOP 0x5298, the area around 0x1D18, the
  mailbox format at 0x125440), which needs decoding next.
- `_NLG_Return2` in the host profile is probably the C++ exceptions of `EeDispatcherTransfer` (the dispatcher's
  unwinding), to be confirmed.
- **Next.** The right-channel drift (decode CRI_ADXI's SJ and mailbox handling); then, toward 60 fps, the items of
  the earlier "Next" (VU0 translation, VU1 thread, a faster IOP, `_NLG_Return2`).

## 2026-12-05 (night) - toward 60 fps: copies, allocations and per-checkpoint work (patches 0050 to 0053)

- **`_NLG_Return2` explained.** `MKSM_PROFILE=host` now prefixes symbols outside the runner with their module and
  lists, for leaves outside the runner, the two runner frames that called them. `VCRUNTIME140!_NLG_Return2` (11.5 % of
  the game thread in 3D) and `_intrinsic_setjmpex` (1.9 %) are the nearest exports before the real `memcpy`/`memmove`
  and `memset` bodies, which the DLL does not export (its `memcpy` export is a stub). The C++ exceptions of
  `EeDispatcherTransfer` are not the cost: a temporary counter measured about 170 throws a second at about 15 us each,
  2.5 ms a second.
- **Patch 0050: the XGKICK reset keeps its buffer.** `VU1Interpreter::resetScheduler` reset the XGKICK state with
  `m_xgkick = {}`, a zeroed 64 KB temporary copied into place, at every launch (twice for VU0: `reset()` and
  `execute()`). Only the transfer fields are reset now; the buffer is written before it is read. Test: a shorter
  packet after a longer one in the same interpreter is sent alone (a guard: it passes without the fix too).
- **Patch 0051: DMA chains reuse their buffer.** A chain (mode 1) gathered its data into a new `std::vector`, freed
  when the transfer had run: megabytes a frame for VIF1, with fresh pages from the system and a copy at every growth.
  The largest buffer is kept and the next chain starts from it. Test: a shorter GIF chain after a longer one sends only
  its own data (a guard).
- **Patch 0052: `processPendingEvents` fast path.** Called at every return of generated code to the dispatcher, it
  locked the event mutex twice, read the host clock and swapped in a fresh event deque. It now returns at once when no
  event was posted, no timer interrupt is pending and the next deadline's cycle has not come (every producer sets
  `m_checkpointPending`). Test: an event posted between dispatches wakes a thread of higher priority at the next
  return (a guard).
- **Patch 0053: the EE timers in batches.** `advanceEeTimers` ran at every checkpoint (32 counted cycles) with a map
  lookup of GIF_STAT and a walk of the timers. The cycles are added up and applied when the next enabled timer
  interrupt can come or before a timer register is read or written; GIF_STAT's FIFO count is still cleared at every
  call, through a cached pointer. Test: steps of 7 cycles raise the interrupt at the first step past the compare
  cycle, with live counts and distances in between.
- **Tried: the cycle accounting.** A temporary `MKSM_EE_CYCLE_PCT=50` (half the checkpoint cycles, like PCSX2's EE
  cycle rate) did not change the frame rate: the game is held back by the host, not by the counted cycles.
- **Measured** (quick build, window title every 3 s, first level): the scene with the characters 28-44 fps (30-34
  before), the opening shot 60. In the profile memcpy fell from 11.5 % to 5.6 %; the game thread now: IOP 18.6 %,
  VIF1 with the VU1 launches 18 % (launches 13 %), VU0 microprograms through the interpreter 14 %, waiting for the
  vertical blank's host time 11 %. Tests 510/510, IOP suites pass.
- **Next.** The large items: VU0 translated by `tools/vu1gen`, the IOP off the game thread, VU1 on its own thread.

## 2026-12-06 - the VU0 microprograms translated (patch 0054, `tools/vu1gen` VU0 mode)

- **What the VU0 cost was.** A temporary counter in `executeVU0Microprogram`: in the first level one VU0 image
  (micro memory hash `C6A01BC1D56A3063`), about 22,000 launches a second from three entries (0x0008 about 38 VU
  cycles, 0x04B8 24, 0x0588 32), each about 6.4 us in the interpreter (14 % of the game thread). The game uploads the
  same code again about 450 times a second. The image is assembled from four pieces of the ELF
  (`config/vu0_images.txt`).
- **MAC and status are not needed.** The game's code never reads the VU0 status register with CFC2, and each of its
  73 CFC2 reads of VI17 (MAC) and 6 of VI18 (clip) comes a few instructions after a VU0 macro instruction that
  rewrites them (a scan of the whole ELF). So, as for VU1, the translation does not produce the MAC and status flags
  a launch leaves; everything else copied back to the EE is exact, the clip flags included.
- **`tools/vu1gen` VU0 mode** (written by a subagent, `tools/vu1gen/PROGRESS.md`): 4 KB code and data, VU0's
  reserved instructions refused, timing classes kept per entry; the VU1 output is byte for byte unchanged. All 16
  VCALLMS entries and 7 E-bit continuations are translated (only the continuation after the last E bit, which runs
  into zero pairs, is refused). Offline against upstream's VU0 interpreter: 4,600,000 synthetic launches with the
  fast arithmetic and 1,150,000 with the reference arithmetic, 0 mismatches; 39 to 58 times faster on the three hot
  entries.
- **Patch 0054: a VU0 microprogram handler.** `PS2Runtime::setVu0MicroprogramHandler`: called for each launch with
  the VU0 state prepared from the context as for the interpreter; it returns true when it ran the launch, and the
  state goes back to the context either way. Test in the VU0 expansion test (a handler that runs the launch, one that
  leaves it to the interpreter).
- **`src/vu0_runtime.cpp`** installs it: `MKSM_VU0=0|1|verify|verify:<n>`, `MKSM_VU0_STATS=1`, as for VU1. The
  program is looked up again only when the VU0 code generation changes.
- **Verified in the game:** `MKSM_VU0=verify` (every launch also run by the interpreter), 90 s through the menus into
  the first level: 971,219 launches compared, 0 differ; `verify:20` at full speed, 100 s: 73,459 compared, 0 differ.
  A second VU0 image (`4426DE8C99EA7562`, about 10 launches in a run) stays with the interpreter. The picture in the
  cutscene is right (capture at 70 s).
- **Frame rate** (quick build, first level, window title every 3 s): the scene with the characters **38-60 fps**
  (44, 56, 60, 54, 38) against 30-42 with `MKSM_VU0=0` in the same build; the opening shot 60.
- **Next.** Still not a stable 60 with the characters: the IOP (about 19 % of the game thread), VIF1 with the VU1
  launches (about 18 %), and the pacing wait.

## 2026-12-06 (later) - toward a stable 60: IOP interpreter, VIF1 unpacks, GIF path, VU1 snapshots (patches 0055 to 0058)

Measured in the first level with the scripted pad (quick build, window title every 3 s, one game instance), the
scene with the characters from about 60 s; profiles with `MKSM_PROFILE=host`, which itself costs a few fps.

- **What the IOP does in 3D.** A temporary trace (instructions by IOP thread and 64-byte block, idle cycles; not
  committed): about 7.4 M instructions a second, 85 % of the IOP's cycles idle; CRI's ADX decoder thread
  (`CRI_ADXI.IRX` entry `+0x5530`) runs 5.4-6.4 M, SNDFI's thread (`SNDFI.IRX` `+0xA478`) 1.7 M, `CRI_ADXI` `+0x88`
  0.3 M. Real decoding work, not a spin. But each interpreted instruction cost about 23 ns.
- **Patch 0055: the IOP interpreter's fast paths.** `IopMemory`'s RAM accesses (fetch, loads, stores, with the
  written-RAM marks) are inline in the header, the rest out of line (`readSlow32` and so on); the import decoder runs
  only on a `jr ra` (an import stub starts with one); the DMA start check after each instruction is an inline test.
  The IOP went from 18.6 % to 12.5 % of the game thread at the same instruction rate (about 15 ns an instruction).
  Test `testMemoryAccessPaths` in the IOP import tests (mirrors, written marks, unaligned halfwords and words, the
  last RAM word, the scratchpad).
- **Patch 0056: VIF1 UNPACK fast path.** Without mask, without row addition, with CL >= WL and a known format, an
  UNPACK goes through `unpackUnmasked` instead of the per-field loop; same results. UNPACK and the VIF1 parser went
  from 5.3 % to about 4.5 % (the unpack is mostly copying). Test: every format, four write cycles, both extensions
  and a destination that wraps, against the masked path with a zero mask.
- **Patch 0057: PATH1 straight to the GS.** A PATH1 packet into an empty arbiter queue is drawn first whatever is
  queued before the next drain (PATH1 has the highest priority, the sort is stable), so the arbiter hands it to the
  GS at once instead of copying it into a new vector. Test in the memory tests.
- **Patch 0058: the GS thread spins before it sleeps.** The worker of patch 0047 slept whenever its ring was empty,
  and the game thread woke it with a system call for nearly every packet (about 2 %); it now waits up to 200 us
  (yielding) for the next record first. Test in the GS tests (packets while it spins and after it sleeps).
- **VU1 snapshots replaced by an undo log** (`tools/vu1gen/runtime`, `src/vu1_runtime.cpp`). The game makes about
  65,000 VU1 launches a second in 3D; the 14 MSCNT continuations of the cutscene image `cut` may reach an indirect
  jump, so each of their launches copied the 16 KB of data memory first in case it had to be handed back to the
  interpreter (never happened: 0 in every run). Now SQ and ISW record the qword they change while `vu1nUndo` points to
  a log, and a hand-back puts those back (`vu1nUndoStores`). Test `undo_log_puts_back_what_the_stores_changed`;
  `scripts\build.cmd -Tests` now also runs `vu1n_tests`. In the game with `MKSM_VU1=verify:20 MKSM_VU0=verify:20`,
  90 s: 78,722 VU1 and 38,793 VU0 launches checked, 0 differ.
- **Frame rate.** The scene with the characters, window title every 3 s: before these changes 38-60; after 0055
  mostly 60 with dips to 38-50; after 0058 dips to 48-56; with the undo log 60 60 60 60 56 44 60 60 60 60 60 (one dip,
  the rest 60). Pictures at 66 s and 72 s right. All tests pass (513 + IOP + SPU2 + vu1gen).
- **Next.** The remaining dips: the IOP (about 12 %) and the VU1 launches with VIF1 (about 26 % of the game thread)
  could each run on their own thread; the GIF path still copies each packet into the GS ring.

## 2026-12-06 (night) - VIF1 and GIF DMA on a worker thread (patch 0059)

- **Why.** In the characters scene one big VIF1 DMA a frame (about 7 ms, about 1,100 VU1 launches) ran on the game
  thread, then the next frame's game logic. The game only checks the transfer at its next sceGsSyncPath (VIF1_STAT,
  GIF_STAT reads after the field wait), so the transfer can overlap the game logic, as on the console (PCSX2's MTVU).
- **Patch 0059.** `PS2Memory::startVif1Worker`: processPendingTransfers copies the GIF and VIF1 data into a batch
  (DMA chains are moved, normal transfers copied) and ends the channels at once as before; a worker thread runs the
  batch (GIF PATH3, then VIF1 with its VU1 programs and their XGKICKs, then the arbiter drained). The EE waits for the
  worker (`syncVif1Worker`) at every access to what it owns: the GIF and VIF1 registers and FIFOs, VU1 memory, the GS
  privileged registers except a CSR read (the field poll), the GS stubs (`syncCoreSubsystems`), the native GIF chain
  paths, sceGsExecStoreImage's read-back, the callback setters. `PS2X_VIF1_THREAD=0` keeps everything on the game
  thread. The upstream VU1 callbacks and `src/vu1_runtime.cpp` no longer look up the scheduler's current thread from
  the worker and write VPU_STAT only when its D/T bits change; the VU0 store helpers no longer share the VU1 undo log
  pointer (`tools/vu1gen/runtime/vu1n.h`).
- **Verified.** All tests pass (ps2x with 2 new worker tests, IOP, SPU2, vu1n_tests 44 cases). **Not verified yet:**
  a run of the game (frame rate in the characters scene, picture, sound, `MKSM_VU1=verify:20 MKSM_VU0=verify:20`).
  Note: `readIORegister` does not decode the VIF1 registers (VIF1_MARK reads the stored write value), an upstream gap.
- **First run in the game** (quick build, 100 s, pad script): no error in the log; title fps from 42 s: 42, then 60 at
  every reading (every 3 s) up to 99 s, through the characters scene where the dips to 44-56 were. The picture was
  watched by the user, not checked with a screenshot; `verify:20` not run yet.
- **The user's verdict** (same run): "60fps stable, it seems"; the sound effects and voices are normal, **the music still
  scratches** - next: an in-depth look at the music stream.

## 2026-12-07 - the music scratching: no time slicing on the IOP (patch 0060)

- **Measured first.** With patches up to 0059 the menu music had 17 clicks in 38 s (`snd-notes/click_check.py`
  against the decoded ADX), all on the right channel: one per 16 KB ring lap from 22 to 27 s, then a whole-lap slip.
  The output to the device was clean (`MKSM_TRACE_AUDIO=1`: no gaps, no overflow). `MKSM_VIDEO=pal` (50 Hz) gave
  4 clicks and the same lap slip: the frame rate changes how often it shows, it is not the cause.
- **The SIF trace** (`MKSM_TRACE_SIF`, temporary) showed the EE sending the right ring 0x400 bytes less than the
  left in one frame (the IOP reported one ADMA half handed back for the left channel only), then lasting deficits of
  0x340 / 0x740 with right read positions off the 0x200 grid (...CC0).
- **The driver.** CRI_ADXI (base 0x51E00) PSMOUT refill at +0x5298: when the SPU2's ADMA moves to the other half it
  hands back the played part of each channel's ring, left then right, `GetChunk(data, 0x200)` + `PutChunk(free)` per
  channel, without checking that a whole 0x200 came. Its ADMA buffers are its own (0x609C0 core 0, 0x619C0 core 1,
  4 KB loops, `sceSdBlockTrans` mode 0x10).
- **The cause.** The IOP scheduler picked, at the end of every emulator time slice, the ready thread of best priority
  and among equals the lowest id, not the thread it had cut. The IOP has no time slicing: a thread keeps the CPU
  until it waits, yields or a higher-priority thread is ready. So a thread of CRI's priority ran in the middle of the
  refill, between the left and right handbacks, and the mailbox the EE reads saw only the left one; the right ring
  got less data, a later refill found less than 0x200 in it and handed back a partial block, which kept the right
  channel off the grid until playback overtook the writes.
- **Patch 0060** (`ps2xIOP` kernel): the thread whose slice ended without waiting or yielding goes on first among
  its priority (`RotateThreadReadyQueue` still lets the others run). Tests (`ps2xIOP/tests`): an equal-priority thread
  of lower id that wakes while another works does not get the CPU; a higher-priority one still preempts.
- **Verified.** Menu, same recording as above: **0 clicks**, all 284 windows aligned with the track (none skipped),
  the rings never out of step (2,102 pairs). A 100 s run to the characters scene: rings never out of step (2,239
  pairs), 58-62 fps with the trace on. All tests pass. **Confirmed by ear** (user, 2026-12-07): no scratching
  left in the music, the game stays at 60 fps (the NTSC mode remains the default).

## 2026-12-07 - the game's debug menu (`MKSM_DEBUG_MENU`), and game speed against frame rate

- **The debug menu.** The game keeps its developers' debug menu; ermaccer's MKSMHook (US release) reaches it by
  rewriting the pause menu's Continue entry (0x4C6FD8: text 0x19F, handler 0x1AAE80). On the PAL disc the table is at
  0x4C72C8 (Continue: text 0x1A4, handler 0x1AA9C0) and the code 0x2D0 bytes higher, so the debug menu's handler is
  0x1AB150 (it builds its menu from 0x4C7690). `MKSM_DEBUG_MENU=1` (override module, `configureDebugMenu`) rewrites
  the entry once after the ELF is loaded, after checking that it holds the expected values.
- **How to open it.** In a level, **Select** opens the pause menu (Start opens the map and stats screen, which has no
  Continue); its first entry then opens the debug menu: Reload Level, Map Select, Save Menu, God Mode On, P1 / P2
  Fatality Level, Warp Player. Map Select lists the rooms ("Wu Shi - Map 01", 03, 04, 13, 15, ...); Cross loads one.
  Map Select opens on the current area's rooms; **Triangle** goes back to the level list (Tombs, Wasteland, Foundry,
  Wu-Shi, Forest, Netherrealm, Evil Monastery, ...), Cross on a level lists its rooms. The list comes from the game's
  room table (110 rooms, 8 areas of 32 slots; entries with the enabled word 0 are left out), which keeps cut and beta
  maps: some never loaded right or crash on the PS2 too (user), so a failure there is not by itself a recompilation
  bug; test the rooms of the final game first.
- **Verified** (captures, quick build): after the scripted start,
  `MKSM_PAD_SCRIPT=...,29.5:cross,95:select,98:cross,100:down,101.5:cross,103:down,104:cross` opened the pause menu,
  the debug menu, Map Select, and loaded Wu Shi Map 03: its camera intro played, then Liu Kang in the new room with
  the HUD at 128 s; no errors in the log. Not yet done: the other entries (Warp Player, Save Menu), the rooms of
  the later areas, a play through the whole game.
- **Game speed against frame rate** (analysis only, nothing changed). The game has no delta time: one fixed logic
  step per frame, timed by its vertical blank callback (0x26F2A0 counts vblanks) and its frame wait (0x274940 polls
  CSR FIELD; 0x67BA5C selects 30 fps mode). The PAL flag (0x4E5CAC) is read at about 79 places, with 1.2 / 0.8
  speed factors, so 60 Hz in the NTSC mode and 50 Hz in PAL both run at the right speed. More frames shown than
  logic steps would need frame generation or interpolation, not a timing change. A related point for later: the host
  presents with raylib's `SetTargetFPS(60)` and no vsync, independent of the emulated 59.94 Hz vblank clock, which
  can beat against the display (not measured yet). Frame pacing is postponed (user, 2026-12-07).

## 2026-12-07 (later) - saves from PCSX2, the statue save's white void, the 2x resolution

- **The user's verdict on the sound**: no scratching on any sound; the music in game was the one that scratched, and
  it is clean since patch 0060.
- **Saves from PCSX2.** The user's PCSX2 cards (`saves/`, git-ignored) hold a US save (`BASLUS-21087`: Scorpion and
  Kung Lao, Goro's Lair, 7 %). `tools/mc_import.py` reads the card's file system and copies a save directory into
  `game/mc0`; `--as BESLES-53524` renames it for the PAL game, which reads it under its own name (the data is the same
  format): the Load Game screen lists both, loading Scorpion puts him at a statue (Wu Shi Map 06 by the room trace, below), and saving at the
  statue writes `BESLES-53524` back (the time went from 0h 27m to 0h 28m). The game loads the card at boot ("Loading
  data"), and the Load Game check takes about 7 s. Pad script to the Scorpion save (short taps; the main menu repeats
  a direction held 0.25 s, the save list needs more than 0.08 s):
  `MKSM_PAD_SCRIPT=6:cross,9:cross,26:start,33:down:0.08,34:down:0.08,35:down:0.08,36.5:cross:0.08,55:cross:0.15,58:down:0.08,59.5:cross:0.15`
  (gameplay at about 86 s).
- **The white void behind the statue save** (also in PCSX2, the user's screenshot): R2 at the statue, the first slot,
  left to Yes on the overwrite question, Cross (`...,88:r2:0.15,100:cross:0.15,103:left:0.08,104.5:cross:0.15`). The
  check after Yes shows the "Checking memory card" box over a white and blue void for about a second; the first
  check (after R2) has a black background, and the save list a darkened copy of the scene, both right. A GS dump
  (ticks 6150-6500, `mksm-vu1-build/gsdump-void.bin`, 655 MB) shows the void frames (ticks 6277-6333) draw 32 batches
  and no scene: the screen effects run on a buffer nobody clears, and the bright parts (the sky's blue, the light)
  spread. Not followed further: the user called it a non-issue for now.
- **2x resolution** (the user wants a sharper picture, later through an in-game menu): `PS2X_GS_SSAA=4
  PS2X_GS_PROGRESSIVE=1` (paraLLEl-GS's high-resolution scanout, 1280x896) held 60 fps in the first level and looks
  sharper; captures 3 s apart moved 3 pixels vertically now and then, not yet told apart from camera motion (the
  first try of this mode shook, the field parity).

## 2026-12-07 (evening) - the room-by-room pass: tools, first results

- **Pictures from inside the game** (`patches/0061`): `PS2X_SHOT_DIR=<folder>` saves the presented picture as
  `t<seconds>_f<frames>.png` every `PS2X_SHOT_EVERY` seconds (4 by default), on a thread of its own. Captures of the
  window came out white while the user's computer was locked. Test: the interval grid and the name.
- **How the pass runs** (a scratch driver, not committed): a new game (Liu Kang, Wu Shi Map 01), then for every room
  Select (pause), Cross (debug menu), Down the first time only (the debug menu keeps its cursor), Cross (Map Select:
  the current area's rooms, the cursor on the current room), then Down and Cross for the next room, or Triangle (the
  level list), the area, Cross, the room; 36 s a room; a picture 24 s after the load. Saves aside during the runs.
- **Wu Shi**: Maps 03, 04, 05, 06, 07, 08 load and play (05 and 08 open with their scene: the Goro-like beasts, the
  "Wu Shi Academy" title); **Map 09 locks up**: about 18 s after the load the picture stops changing for good, Liu
  Kang does not move, attack, or answer Start and Select, while the game loop runs normal frames (the main thread's
  backtrace is the gameplay frame wait; disc reads end as usual). A script waiting for an event, to look into.
- **From the Scorpion save** (Wu Shi Map 06, see below) to Wu Shi Map 01: the game jumped to 0x15E9C14 (heap, no code:
  `missing-target`) from a list walker (0x340E88 / 0x340ED0) calling a function pointer 0xC below its argument, and
  hung (white screen). Not yet repeated.

## 2026-12-07 (night) - an unlocked test save, the room trace, two more translated VU programs

- **The room trace** (`MKSM_TRACE_ROOM=1`): a host thread reads the room manager every 100 ms and prints
  `[mksm-room] <s> map <n> (0x.., area <a>) <name>` on every change. The manager at 0x5E32C0 holds the current map
  index at +4 (0-based); the room table at 0x4E1260 points per map to a record (+0 enabled, +0x1C name, +0x48 map
  number). It gave the ground truth the pass needed: the Scorpion save starts in **Wu Shi Map 06**, not Goro's Lair
  as written above (the card's slot text names the last area title), so the earlier save-based results were for the
  wrong area and were rerun.
- **Stick directions in the pad script**: `lup`, `ldown`, `lleft`, `lright` push the left stick to its end for the
  press (`<s>:lup[:hold]`, alone or with buttons). Tried because the card dialogs of the debug Save Menu ignore every
  direction (D-pad, stick, long holds); they still do, so saves are made at a statue instead.
- **The unlocked save** (git-ignored: `game/mc0/BESLES-53524`, copies in `saves/mc0-unlocked` and the old card in
  `saves/mc0-before-unlock`): slot 1, Scorpion at the Wu Shi Map 06 statue, after the debug menu's God Mode On
  (sub_1BB130: both players' upgrades to their maxima, the fatality level 3, full health) and a save at the statue.
  The save structure (pointer at 0x4D8E70, a slot is 0x5430 bytes, at 0x1328 and 0x6758 in the card file): upgrade
  levels at +0x1C4 (P1) and +0x1E0 (P2), 28 items, maxima in 0x4CC738 (items 0-3 and 27: 5, the others 1); player
  records at +0x4BA0 + 0x60 per player (+4 experience, spent in the shop; +0x18 maximum health; +0x40 fatality level).
  Verified on the card: both players [5,5,5,5,1 x 7,0,0,1 x 14,0] (items 11 and 12 stay 0 after God Mode), 3000
  experience. Load script: the Scorpion one above; Scorpion stands at the statue by about 86 s.
- **Two VU programs that were never translated** (`MKSM_VU0_IMAGE_DIR=<folder>`, new: writes every VU0 micro memory
  that is not a translated image to `vu0_<hash>.bin` and logs each interpreted entry once). Wu Shi Map 05 ran at
  14-16 frames a second; `MKSM_VU1_STATS` and the new dump showed one VU1 image and one VU0 image running on the
  interpreter:
  - VU1 `gametail` (hash 3D1842CECA35E6F2): sub_23E0A0(0x49FBC0, 0x4A2370) at 0x23FD1C uploads the tail of the
    gameplay image to the start of micro memory; its entries are the gameplay image's minus 0x14D0.
  - VU0 `scene2` (hash 4426DE8C99EA7562): 2048 bytes from 0x49A9D8 and 592 from 0x49B1E0, 16 VCALLMS entries.
  Both added to `config/vu1_images.txt` and `config/vu0_images.txt`. Wu Shi Map 05 now holds 60. `MKSM_VU1=verify:50
  MKSM_VU0=verify:50` over the area: about 70,000 VU1 and 40,000 VU0 launches checked, no difference, nothing left
  on the interpreter.
- **The slow areas again, from the unlocked save** (36 s a room, `MKSM_TRACE_ROOM=1 MKSM_TRACE_AUDIO=1`, the window
  title's rate every 4 s): Tombs Maps 1-9, 13, 16, 18, 20, 21, 25, 26; Foundry Maps 1-6, 8-10; Wu Shi Maps 01, 03-09;
  Forest Maps 1-3, 5, 8-10, 15. Every room holds 60 outside its load (the picture stops for 2-4 s while a room
  loads); the lowest readings outside loads are 58 (Tombs Map 1, Forest Map 15). Forest Map 9, at about 20 before,
  is at 60. The two drops in the middle of a room (Tombs Map 20, Wu Shi Map 06) are the driver reloading the room it
  stood in. No VU program ran on the interpreter, and the audio trace counted no gap and no missing frame in the
  four runs (about 38 minutes).
- **Sound gaps, where they came from**: the SPU2 mixes at the audio device's pace, but only while the IOP keeps its
  stream buffers filled, and the IOP runs on the game thread from the EE's cycles (`checkpointDue` already brings
  the EE clock up to the host clock, and the IOP with it, with a debt of at most 20 ms run in a quarter of each
  10 ms window). In a slow room the game thread has no time left over for that, the IOP falls behind, the SPU2
  waits for its refill, and the ring runs dry: the crackle the user heard in the slow rooms. With the rooms at 60
  there are no gaps; the structural fix (the IOP on a thread of its own, so that nothing the game thread does can
  starve it) is the next step.

## 2026-12-07 (night) - the IOP on a thread of its own (patch 0062)

- **What**: the IOP (and the SPU2 it mixes into the output ring) runs on a thread of its own, every millisecond, up
  to whichever is further: the EE cycles the game thread accounted, or the host time since the thread started
  (`runtime/ps2_iop_clock.h`). The game thread only publishes its cycle count. Every call from the EE into the IOP
  (RPCs, SIF transfers, modules, IOP memory, the debug snapshot) takes the IOP lock and first brings the IOP up to
  the EE's cycle, as on the game thread. The IOP's commands to the EE (`isceSifSendCmd`) queue an EE interrupt
  handler; from the IOP thread they are handed to the game thread, which queues them at its next cycle accounting.
  The IOP's host-time budget goes from a quarter of each 10 ms to three quarters, since the thread runs nothing else.
  `PS2X_IOP_THREAD=0` keeps the IOP on the game thread.
- **Why**: on the game thread the IOP only got time from the EE's cycles, so a slow frame, a long host call or a
  load left it behind and the SPU2 waited for its buffers (the crackle in the slow rooms). Now nothing the game
  thread does can hold the sound back; this is the "async" behaviour the user asked for (PCSX2's async mode).
- **Tests**: `PS2IopClock` (the clock rule); "the IOP thread follows the host clock and catches up with the EE"
  (the IOP runs 20 ms on host time while the EE stands still, and an RPC finds it at the EE's cycle when the EE is
  15 ms ahead); the two batch tests of patch 0046 now run with `setIopThreadEnabled(false)`. 521 runtime tests,
  the IOP tests and `vu1n_tests` pass (the image-list test now expects `gametail` and `scene2`).
- **In the game** (Wu Shi Maps 01, 03-09 from the unlocked save, 9 minutes): every room at 60 outside loads, the
  audio trace with no gap, no missing frame, no overflow (the ring between 2400 and 2880 of 2880 frames), no jump.
  Loads look the same as before (9 readings of 0 fps against 11). Not yet heard by the user.

## 2026-12-07 (cloud) - audit of the IOP thread (patch 0063)

- **Tried**: read-only audit of every `IopHost` callback the IOP can make from its thread, every runtime path to
  `m_iopSubsystem`, the SPU2 ring's single writer, shutdown and reset (`docs/research/2026-12-07-iop-thread-audit.md`).
- **Found (certain, from the code)**: one race. `g_rpc_packet_index` / `g_rpc_server_index` were plain `uint32_t` drawn by
  the IOP thread (`allocateIopHandle`) and the game thread (`sceSifBindRpc`) without a common lock: two draws could get the
  same descriptor slot. `patches/0063` makes them `std::atomic` (`fetch_add`). Also noted, not changed: a benign torn
  read in `PS2AudioBackend::onSoundCommand`, SIF commands drained only when the EE accounts cycles, `iopThreadLoop` has
  no try/catch. The ring's single-writer rule, the lock order and the shutdown order hold.
- **Verified on Linux**: all IOP suites pass; `ps2x_tests` 521 of 522 pass, the failure being the known Linux-only
  FTOI test. New test "IOP handles from two threads never share a pool slot". Not run: ThreadSanitizer, the game.
## 2026-12-07 (cloud) - heap jumps at area changes: research and a diagnostic (patch 0064)

- **What**: cloud task 3, from the runtime sources only (no game, no run). Full note: `docs/research/2026-12-07-heap-jumps.md`.
- **Certain from the code**: a miss in `dispatchGuestBranch` is reported **only the first time per process**
  (`m_missingFunctionReported`); the default policy `ContinueToTarget` leaves `ctx->pc` on the bad address and the
  dispatcher spins on it, which is the hang (inferred loop, not observed). The runtime's own allocations
  (`guestMalloc`, private heap `0xA0000-0x100000`) cannot overlap the game's heap, and `guestFree` of a game address is
  ignored. The VIF1/GIF worker (0059) only reads RAM. Dispatch reads the target before the delay slot and sets `ra`
  first. `0x7F7F00FF` is odd, so it is data, not an address.
- **Ranked candidates** (inferred): (1) game-side stale pointer or uninitialised memory exposed by a different heap layout
  (the game's heap is 1 MB smaller, memory is zero-filled); (2) an IOP reply/SIF write arriving at a different time than
  on the console (`sceSifDmaStat` always "done"); (3) an EE interrupt-style handler (SIF command, DMAC/INTC) entering at
  a point the console would not; (4) exhaustion (invocation stacks never released, wrapping RPC pools); (5) a runtime race.
  The three events predate patch 0062, so the IOP thread is not the cause.
- **Diagnostic** (`patches/0064-trace-guest-writes.patch`, off by default): `PS2X_TRACE_GUEST_WRITES=1` keeps a ring of
  512 entries (IOP writes into EE RAM, `guestMalloc`/`guestFree`, thread index) and, at the first `missing-target`
  report, prints `[guest-trace]` lines for the entries overlapping `target`, `a0`, `s0`, `v0`, `v1` (+-0x40) and the last
  8. Tests (`PS2GuestTrace`, 4 cases): off records nothing, overlap queries, ring wrap, thread indexes and the text.
  Linux: IOP suites pass, `ps2x_tests` 524/525 (the known GCC FTOI artifact).
- **Not verified**: anything about the game. The event has not been reproduced; the note says how to read the output.
## 2026-12-07 (cloud) - IOP interpreter benchmark and one cheaper fetch (patch 0065)

- **Benchmark** (in `ps2_iop_emulator_tests`): a synthetic IRX thread loops over lw, addu, sw, addiu, andi, bne, sll, xor and
  j; the test always runs 2,000,000 IOP cycles and checks the accumulator word (0x55F87F27) and the instruction count,
  so it also guards that the interpreter's behaviour does not change. `PS2X_IOP_BENCH=<million cycles>` runs longer and
  prints M instructions/s (no pass/fail).
- **Measured** (Linux, g++ 13, Release, 2 cores, 50 M cycles, 3 runs): before 82.8-86.9 (about 86.5) M instr/s, after
  92.1-92.4 M instr/s, about +6 %. That is about 2.5x the real IOP clock (36.864 MHz) on this loop; the loop has no
  import calls or interrupts, so it measures the fetch/decode/execute path only.
- **Change**: `step()` fetched the instruction word twice (once for the `jr ra` import check, once inside
  `executeInstruction`); it now fetches once and passes it (`executeInstruction(cpu, instruction)`; the one-argument
  form stays).
- **Looked at, left alone**: `read32`/`write32` already have inline RAM fast paths, `checkInterrupt`, `schedulePendingDma`
  and `libsd.dueCycle()` are inline flag tests, `imports.decode` runs only for `jr ra`. No profiler (perf) in the cloud;
  further gains would need a decoded-instruction cache or fewer per-instruction state writes, a bigger change not tried.
- **Not verified**: the game (Windows). Real-world IOP load is dominated by whatever the sound drivers run, not this loop.
## 2026-12-07 (cloud) - what calls `_NLG_Return2` (task 5)

- **Found** (by reading the patched runtime; no game): the runtime and the generated code contain no `setjmp`,
  `longjmp` or SEH. The EE's thread switches are C++ exceptions (`EeDispatcherTransfer`, thrown by `blockCurrent`,
  `transferIfRequested`, `invokeCurrent[Sequence]`, `exitCurrent`, caught in `EeScheduler::run`), which on MSVC x64
  unwind every recompiled guest frame between the syscall and the dispatcher and return through `_NLG_Return2`. The
  time-slice switch does not throw (`checkpointDue` returns). So the 12 % is per blocking syscall and callback.
  Full note: `docs/research/2026-12-07-nlg-return2.md`. The frequency and the cost per throw are inferred only.
- **Added**: `patches/0066-trace-ee-transfers.patch`, counters by kind and, with `PS2X_TRACE_EE_TRANSFERS=1`, a
  `[ee-transfer]` line per second with the number thrown and the throw-to-catch time. Off by default, no behaviour
  change. Test "EE dispatcher transfers are counted by kind".
- **Next**: run it on Windows; if `total_unwind_ms` is large, make blocking syscalls return a transfer status instead
  of throwing (recompiler change).
## 2026-12-07 (cloud) - Discord Rich Presence, first step (patch 0067)

- **What**: `patches/0067-discord-rpc-client.patch` adds `runtime/ps2_discord_rpc.h` (header only): the IPC framing
  (little-endian opcode and length, then JSON), the handshake and `SET_ACTIVITY` JSON, a transport (Windows named pipe
  `\\?\pipe\discord-ipc-0..9`; on Linux a unix socket, which is what lets the tests use a fake Discord) and a `Client`
  on a thread of its own: connect, handshake, wait for READY, set the activity, answer PING with PONG, reconnect every
  15 s when Discord is not there, `stop()` interrupts a blocked read. `src/z_discord_presence.cpp` starts it from a
  static object when `MKSM_DISCORD_APP_ID=<id>` is set (unset: nothing starts). Activity: "Playing MKSM" plus the elapsed time since start; `MKSM_DISCORD_LARGE_IMAGE=<asset key>` adds the large image.
- **Tests** (`PS2DiscordRpc`, Linux): frame bytes and header decoding, JSON escaping, handshake and activity JSON
  (exact strings), a fake Discord on a unix socket (handshake, READY, SET_ACTIVITY, PING/PONG), no Discord (silent, stop
  returns at once), stop while blocked waiting for READY.
- **Not verified**: the Windows named-pipe code (compiled only on Windows), a real Discord. The JSON follows Discord's
  documented RPC format; the presence not yet seen.
## 2026-12-07 (cloud) - the Linux-only FTOI test failure

- **What**: "VU FTOI saturates and CLIP compares with the magnitude of w" failed on Linux only: GCC folds
  `_mm_cvttps_epi32` on the constant inputs and saturates to `0x7FFFFFFF` where the CPU gives `0x80000000`. The test now
  takes its inputs from a `volatile` array (`patches/0068-ftoi-test-volatile-inputs.patch`, test code only, runtime
  unchanged).
- **Verified**: `scripts/linux-tests.sh` from scratch: IOP emulator, import and SPU2 suites pass; `ps2x_tests` 521 of 521.
- **Not done**: the other leftovers of the audit lists (IOP heap library, Sofdec data path, `sceVu0*` w handling) need the
  game to check; most of the 2026-11 "pending" audit items were fixed later (patches 0013, 0014, `rand`/libpkt in the
  configuration).
## 2026-12-07 (cloud) - review of the small-cleanup leftovers (task 8)

No code changed. Read the research log for diagnostics marked temporary or removable and for audit leftovers:
the temporary traces it names (`MKSM_TRACE_SIF`, `MKSM_EE_CYCLE_PCT`, `MKSM_TRACE_VIF1`, `MKSM_VIF1_DUMP`) are no longer in
`src/`, `patches/` or `scripts/` (only `MKSM_CRASH_TRACE` of patch 0026 remains, kept on purpose as a diagnostic). The
audit leftovers of 2026-11-05 (rounding of EE/VU arithmetic, unused instructions) are accuracy trade-offs or behaviour
changes, not cleanups, and cannot be checked without the game. The Linux-only FTOI test failure is fixed by
`cloud/2026-12-07-ftoi-test-volatile` (patch 0068, unmerged). Tasks 2-6 are done on their own unmerged branches.

## 2026-12-08 - the cloud runs merged (patches 0063-0068)

- **Merged** the seven `cloud/2026-12-07-*` branches (sections above; `docs/cloud-notes.md` has the table). Patch 0067
  was regenerated on top of 0064 and 0066: the three added their tests at the same lines of `ps2xTest`.
- **Windows**: `scripts\build.cmd -Tests`: 530 runtime tests (the Discord client's named-pipe code compiles), the IOP
  suites and `vu1n_tests` pass.
- **In the game** (Wu Shi Maps 01, 03-09 from the unlocked save, 9 minutes, with `PS2X_TRACE_EE_TRANSFERS=1
  PS2X_TRACE_GUEST_WRITES=1`): every room at 60 outside loads, no audio gap, no jump (so no `[guest-trace]` output).
- **`_NLG_Return2` measured** (`[ee-transfer]` lines): in gameplay about 120 blocking syscalls and 60 callback
  invocations a second throw, 180 unwinds at 13-17 us each, about 3 ms of every second: 0.3 % of the game thread.
  The 12 % of the 2026-12-05 profile does not hold any more (it was taken before patches 0055-0062, and the IOP no
  longer runs on the game thread); making syscalls return instead of throw is not worth a recompiler change now.
- Discord presence not tried yet: it needs the owner's Discord application id (`MKSM_DISCORD_APP_ID`).

## 2026-12-08 - the rest of the room pass; the 4096-tag DMA limit (patch 0069)

- **Room pass, the remaining areas** (from the unlocked save, `MKSM_TRACE_ROOM=1`): at 60 outside loads: Wasteland Map 2;
  Evil Monastery Maps 1, 2, 3, 5; Netherealm Map 1; Survival 2-7, 10, Vs 8, Practice Map 9; The Wastelands, The Kombat
  Crag, The Pit, The Dead Pool, Kombat Tomb, The Portal, Goro's Lair. No VU program on the interpreter, no audio gap.
  Wasteland Map 13 and Evil Monastery Map 3 load now (the earlier hang and pause-menu block did not come back).
- **Still broken**: Wasteland Maps 10 and 13 show a flat dark gray picture while the frame loop and the IOP run (60 in
  the title); The Tower froze once on its first frame after 10 minutes of loads (a lone load of it ran normally).
  Not yet passed: Evil Monastery Maps 6-8, Wasteland Maps 14-16, the Netherealm list after The Tower.
- **Evil Monastery Map 5 hung in its opening cutscene** (every time, about 8 s in): garbage on screen, "Unrecognized
  FIFO readback PSM" from paraLLEl-GS, the main thread spinning. Not the IOP thread, the VIF1 worker, or the VU0/VU1
  translations (each turned off: same hang). A GS dump showed PATH2 suddenly delivering thousands of draw batches and
  transfers with random fields; a recording of the raw VIF1 stream (a temporary recorder, not kept) parsed cleanly
  but its frame transfer of 3.06 MB ended on a GIF IMAGE tag whose 64 qwords never came. The runtime's DMA chain
  walker stopped after 4096 tags (upstream's guard against looping chains): the cutscene's VIF1 chain is longer, the
  rest of the frame was dropped in the middle of a texture upload, and the GS read what followed as tags.
  **`patches/0069`**: the guard is 1,048,576 tags, with a one-time `[dma] chain ... stopped after` warning; test "a DMA
  chain of more than 4096 tags is transferred whole". Verified in the game: the cutscene plays through and gameplay
  starts at 60, no readback warning.
- **Audio clips for the owner** (`MKSM_AUDIO_WAV`, cut per room by the room trace): menus, Wu Shi Maps 06, 01, 03,
  04, Forest Map 9, Tombs Map 1, the Evil Monastery Map 5 cutscene. The audio trace counted no gap in those runs.

## 2026-12-08 - a parent list that loops during a save load; no EE time slicing (patch 0070)

- **Seen** (2 runs of 12, the unlocked save loading Wu Shi Map 06, `ROOMPASS_START=save`): the load never ends; the room
  trace reads map `0xF5C180`, thread PCs read the same value and the GS registers too. `sub_0023CB98` (called from the
  bone-transform reader `sub_00225ED0`) climbs a node's parent links (`+0x40`) up to the object's root (`object + 0x50`),
  writing each node into the array at `0x6637F8`; the first node of the object in scene slot 1 (records of 0x1C0 at
  `[object + 0x18]`, object `*(0x668A20 + [self + 0x68] * 0x18 + 8)`) had `+0x40 = +0x44 =` itself and `+0x48 =` the
  next record, an identity matrix and zeros: freshly initialised, never linked under the root. The walk then wrote
  that address over all memory above the array, wrapping past 32 MB. `sub_0023CA20` is the same walk; it skips objects
  whose `+0x1000` is 1 (loading, it seems), a test `sub_0023CB98` makes only when `[0x4F531C]` is set. With the first
  walk guarded, the second one filled memory in its place and the main thread then spun in the timer-alarm list at
  `0x486D30` over the damage.
- **Not the cause**: EE time slicing (the five game threads have priorities 8, 16, 18, 24, 25, no thread is created
  after boot (`MKSM_TRACE_THREADS`) and it failed with patch 0070 too); the IOP thread (3 runs with `PS2X_IOP_THREAD=0`,
  3 with it, all clean); host load (3 runs with every core busy, clean). The card was not written between runs.
  Not reproduced since; the cause is open (inferred: an object used before the load finished linking it).
- **Diagnostic** (`src/mksm_overrides.cpp`, off by default): `MKSM_TRACE_NODE_LOOP=1` walks the chain read-only before
  either function; when it loops it prints up to 4 `[mksm-nodeloop]` reports (function, self, slot, object, index,
  the `+0x1000` flag, `[0x4F4EE0]`, `[0x4F531C]`, caller, thread, the first nodes in hex) and skips the call, so memory
  is not destroyed. Whether the game recovers when both walks are skipped is not known yet.
- **`patches/0070`**: the EE kernel has no time slicing. Upstream switched to a ready thread of the same priority at
  the end of each 65536-cycle slice (once interrupts are enabled, patch 0048); now only a thread of higher priority
  takes the CPU there, as on the console and as patch 0060 did for the IOP. The 0048 test "no time-slice switch while
  interrupts are disabled" now expects the peer not to run after EI either. All suites pass. In this game it changes
  nothing visible (no two threads share a priority); 11 save loads after it ran at 60.
- **Wasteland Map 10, the gray picture** (entered by Map Select from the save; GS dumps with `MKSM_GS_DUMP_VRAM`): the
  room is drawn whole (745 batches, Scorpion standing in it, the frame buffer correct halfway through the frame); then
  the frame ends with a full-screen strip (-192..832 x -135.5..376.5, vertex colour black with alpha 255, texels from a
  white patch of the HUD atlas at block 0x3288, `(Cs-Cd)*As+Cd`, alpha test never / fail rgb) that blacks the whole
  frame, and a flat sprite added at FIX 0x0F gives the uniform 15,15,15. No HUD is drawn. Wu Shi Map 06 at the same
  point draws its HUD from the same atlas and no full-screen strip. So the game itself holds a fade-out with the HUD
  hidden, as in a room change that never completes; the picture is right for what the game asks. The loading screen
  ("Elemental Knights") shows normally, the room is visible about 1 s, then fades within 4 s; Start and Cross change
  nothing. No movie is involved (only the boot movie was skipped). Not known: what the fade waits for, and whether the
  console does the same when this room is entered by Map Select (the spawn point may lie in an exit trigger).
  For a check in PCSX2: a pnach with the same two words as `MKSM_DEBUG_MENU` (`patch=1,EE,004C72C8,word,0000019F` and
  `patch=1,EE,004C72CC,word,001AB150`, file `3D02E0BF.pnach`, the CRC of `SLES_535.24`).

## 2026-12-08 (evening) - the in-game cutscenes that stay black: the game's heap is 960 KB short (patch 0071, not built yet)

- **PCSX2 check (by the user, cheat file in the portable PCSX2):** Wasteland Map 10 (Raiden's staff) and Map 13
  (Sub-Zero) play normally when entered by Map Select. So the gray or black screen of the recomp in Wasteland Map 10,
  13 and 16 is a recomp bug. The same happens from a new game as Liu Kang (fully black, and Map Select is not reachable
  afterwards), so neither the save nor the character matters. Room pass: Evil Monastery Map 6, 7, 8 and Wasteland Map
  14, 15 load and play at 60 fps; Wasteland Map 16 ends on the same flat gray (15,15,15, the loading screen's
  background).
- **The cutscene table.** `0x4E7400` (registered by `sub_002B3250`, pointer at `0x6B35B0`) lists the in-game
  cutscenes, 0x18 bytes each: name (`ws10_rdn`, `sub_intr`, `ws15_rdn`, `gor_intr`...), name hash, file index, a second
  number, flags. `sub_00163338` starts a cutscene: it looks the name up (`sub_002B32B0`), sets the manager
  (`0x6B3320`, +0x20 = 1) and calls `sub_002B2780` with the file index (`0x1B44` for Wasteland Map 10, a 2.7 MB file at
  `GAMEDATA.WAE` 0xAFE1000). That queues a load in the game's loader (`0x755DB8`, state machine `sub_00378D08`, jump
  table `0x592AE0`): the first 0x800 bytes with callback `0x2B1D08`, which queues the rest of the file as a stream in
  0x6A000-byte pieces with callback `0x2B2710`.
- **Why it stops.** The loader gives the stream request no buffer, so it allocates 0x6A000 bytes (434 KB) from the
  game's heap; the allocation fails and CRI's file system refuses the read: `E9040818:'buf' is NULL.(adxf_ReadNw32)`
  (caught by tracing `0x42D548`, CRI's error call). The loader stays in state 1 (polling a read that never started), no
  disc read follows, the cutscene player's byte count (`0x6B3588`) stays 0 and the cutscene waits behind its full-screen
  cover for ever. The game loop keeps running (`0x2F44C8` at 60 calls a second).
- **Why the heap is short.** The game's startup (`0x11C1C8`) puts its main stack at 0x1FF0000-0x2000000 (SetupThread)
  and asks SetupHeap for the rest of RAM from 0x780B98: on the console its heap ends at 0x1FF0000. The runtime ends it
  at 0x1F00000, because its own guest pools (RPC packets and servers, TLS, boot mode, 0x1F00000-0x1F30FFF) and the
  stacks of guest invocations (0x1F40000-0x1FE0000) live there: 960 KB less heap.
- **Patch 0071 (written, test added, NOT built or run yet):** `PS2Runtime::setRuntimeGuestArea(poolBase, stackFloor,
  stackTop)` moves that area (upstream's layout stays the default); SetupThread records the main stack and SetupHeap
  with size -1 ends at it when the area has moved (`defaultGameHeapEnd`). The override moves the area to
  0x10000-0xA0000, below the private heap at 0xA0000 (a scan of the game's code found no access below 0x100000).
  Next: build with `-Tests`, then run Wasteland Map 10, 13 and 16 and the other cutscene rooms.
- **`MKSM_HOST_PAD=0`** (override module): the game ignores the real controller and keyboard while a pad script still
  presses (raylib reads the gamepad without focus, so a controller used in PCSX2 reached the test runs).
- **Sound:** the user hears the menu music crunchy from the start, and crunchiness whenever the game drops below 60 fps;
  the output itself reported no gap or starvation and 60 fps outside loads. Not yet measured: the frame times in the
  boot menus.

## 2026-12-08 (cloud) - review of patch 0071 (runtime guest area), built and tested on Linux

- **Built and tested:** `scripts/linux-tests.sh` with 0071 applied: all tests passed (ps2x_tests 535/535, the three IOP suites).
  Verified by tests only; nothing was run in the game.
- **Found: the moved pools collided with the EE kernel's words.** `initializeEeKernelState` (and `SetSyscall`) mirror the
  syscall table at physical `0x11F80 + 4 * n` and write probe words at `0x2F0` / `0x2F8` (`kGuestSyscallTablePhysBase`,
  limit `0x80000`). The override put the RPC packet pool at `0x10000-0x1FFFF`, on top of `0x11F80`: a packet zeroed by
  `rpcAllocPacketAddr` erases a mirrored handler, and a mirrored handler overwrites a packet in use. Fixed: the override
  now uses pools at `0x20000-0x50FFF` and invocation stacks in `0x54000-0xA0000` (19 stacks of 16 KB, was 20), and
  `setRuntimeGuestArea` returns false and changes nothing when the base is below `0x20000`, not 16-byte aligned, or the
  stacks are not above the pools or are beyond RAM. The override logs `[mksm] the runtime guest area was refused`.
- **Found: the runtime's own allocator was still clamped to `0x1F00000`** (`kGuestHeapHardLimit` in `clampGuestHeapBase/Limit`,
  `loadELF`). Harmless with the private heap (the override's case), but a moved area without a private heap would have
  kept the game's `SetupHeap` heap short in the runtime's allocator. Now `guestHeapHardLimit()` returns the end of RAM
  once the area has moved.
- **Found: process-wide state.** `g_runtimeGuestPoolBase` is a global; a second `PS2Runtime` (the tests) inherited a moved
  base. The constructor now resets it to the default; the test checks it. `m_runtimeGuestAreaMoved` was written under
  `m_asyncCallbackStackMutex` and read under `m_guestHeapMutex` or unlocked: now `std::atomic<bool>` (set after the
  stacks are stored).
- **Checked, no change:** no other use of `0x1F00000` / `0x1F` pool addresses in the runtime, IOP host (masks only), GS or
  VIF code; `EndOfHeap` uses `gameHeapLimit()`. Left: `System.cpp` `SetupHeap` and `EndOfHeap` fall back to a literal
  `0x01F00000` only when `runtime` is null (never in the game).

## 2026-12-08 (cloud) - sound crackle research (task 10; no code change)

- **Tried**: read the whole sound path (output ring, raylib callback, IOP thread, libsd pacing, SPU2 mixer). Note
  `docs/research/2026-12-08-sound-crackle.md`.
- **Found (certain, from the code)**: `MKSM_TRACE_AUDIO` only watches the output ring, which is refilled to a fixed level by
  design, so it cannot see stale or repeated PCM. The SPU2 already counts `repeated_blocks`, `holds` and `hold_timeouts`,
  but only in the F1 panel. Sweep-mode volumes are applied at once (clicks). **Inferred, ranked**: the driver's ADMA half
  played before it was refilled (late EE feed); the device clock vs host clock mismatch; volume sweeps; mixer quality;
  raylib/device. Not verified: nothing was run or heard. No patch (time-stretching the output would not cure repeated
  blocks already in the mixed data).

## 2026-12-08 (cloud) - FMV research (task 11)

Read-only research on the runtime's IPU/MPEG support; note in `docs/research/2026-12-08-fmv.md`. Findings: the IPU is not
emulated (registers only); libmpeg is replaced by API-level stubs feeding FFmpeg; MKSM binds only part of them
(`sceMpegAddBs`/`DemuxPss` are not bound, registered callbacks are never invoked), so no data reaches the decoder; and the
stubs `sceMpegCreate`, `sceMpegClearRefBuff`, `sceIpuInit` contain fixed guest addresses of another game's ELF
(0x1717BC, 0x171800.., 0x1209F8, 0x1721E0, 0x126428) that write into MKSM's memory. No code changed, no tests run;
all "inferred" items need a Windows trace.

## 2026-12-09 - patch 0071 verified in the game; a return address without a resume point (Wasteland Map 16)

- Patch 0071 (runtime guest area, as revised by the cloud review) built on Windows, tests pass. In the game the
  in-game cutscenes that stayed black or gray now play: Wasteland Map 10 (`ws10_rdn`, Raiden's staff) and Map 13
  (`sub_intr`, the Sub-Zero fight), from the Scorpion save loaded through the debug Map Select. The theory that
  the cutscenes failed because the save was started with Scorpion or Sub-Zero from the debug menu does not hold:
  the Liu Kang new game failed the same way before the fix, and the same Scorpion save plays them after it. The
  Kung Lao save was not run.
- Wasteland Map 16 loaded and played, then the game thread stopped about a minute into the room (177 s into the
  run) on a missing target `0x0016E364`. The analyzer starts a function at `0x16E360`, the delay slot of
  `sub_0016E310`'s call to `sub_0016A6A0`, so that call returns into the middle of another function, where the
  dispatcher had no resume label. New `tools/return_targets.py` scans the generated code for return addresses
  (`SET_GPR_U32(ctx, 31, ...)`) that fall outside their function and are neither a function start nor a resume
  label: of 13446 functions, this was the only one. `config/recomp.toml` now has an entry point
  `mksm_resume_16e364@0x0016E364`; after the rebuild the scan finds none, and Map 16 ran to 236 s at 60 fps with no
  missing target (the idle player lost to the boss, and the game reached its Game Over screen).
- With that, the three rooms the room pass found gray or black all play their in-game cutscenes: Wasteland Map 10,
  Map 13, and Map 16 (the letterboxed Goro introduction, `gor_intr`). Wasteland Map 15 runs at 60 fps; the "Exit"
  prompt stays on screen for the whole run, so it is not clear whether `ws15_rdn` itself played. The cutscene table
  at `0x4E7400` has 141 entries; the rest were not checked one by one.

## 2026-12-09 - FMV step 0: the movie decode thread never woke (patch 0072)

- Trace with `MKSM_SKIP_MOVIES=0` (boot movie): Sofdec calls `sceMpegInit`, `sceMpegCreate` (mpeg `0x105FBB8`) and four
  `sceMpegAddCallback` (0 error `0x44CCE0`, 1 no-data `0x44CDE8`, 2 stop-DMA `0x44CE90`, 3 restart-DMA `0x44CEB8`),
  then nothing: its decode server (`0x449E50`, reached through the function table at `0x5AD618`) never ran, and no
  disc read happened for the movie. The server runs on CRI's idle thread (thread 5, `0x414AA8`, priority 25), which
  sat in SleepThread and suspended. CRI's helper at `0x4157A8` resumes it with `ResumeThread(id)` and wakes it only
  when the call returned `id`, as the EE kernel's SuspendThread, ResumeThread and WakeupThread do; the runtime
  returned `KE_OK`. **`patches/0072`**: the three return the thread id on success (test "SuspendThread, ResumeThread
  and WakeupThread return the thread id").
- With it the decode server runs and calls `sceMpegGetPicture(0x105FBB8, 0xECDD80, 0x300)` (768 macroblocks,
  512x384), which then waits forever in the runtime's MPEG stub: no data reaches its FFmpeg decoder. Sofdec feeds
  the decoder as Sony's samples do: its no-data callback builds a DMA channel 4 (to IPU) chain of REF tags, one per
  2048-byte sector of its ring (`sub_0044C388`, ring object at handle+0x1198), and starts the channel; the stop and
  restart callbacks pause it. Next: in the stub, call the no-data callback when the decoder needs data, read the
  channel 4 chain into FFmpeg and complete the transfer.
- **`patches/0073`**: when the decoder has no frame, the runtime's `sceMpegGetPicture` stub calls the game's
  `sceMpegCbNodata` callback on the current thread (a0 the mpeg, a1 a callback data block of type 1, a2 its data),
  then reads the DMA channel 4 transfer the callback started (normal or chain mode: REF, REFE, REFS, CNT, NEXT, END)
  into the FFmpeg decoder and leaves the channel as the DMAC would at its end (STR clear, QWC 0, MADR after the
  data, TADR after the last tag), where Sofdec reads how much it consumed; with no transfer it retries on the next
  vertical blank. Upstream's `readIORegister` ends a channel's transfer whenever its CHCR is read, so the stub reads
  the registers through a new `PS2Memory::peekIORegister`. Test "sceMpegGetPicture pulls the bitstream through the
  no-data callback and DMA channel 4". **Verified in the game** (`MKSM_SKIP_MOVIES=0`, boot): the Midway logo movie
  plays with the right picture and colors at about 30 pictures a second (146 `GetPicture`, 9 pulls), then the game
  goes on to the autosave notice. FFmpeg logged one "ac-tex damaged" in the movie. Sound of the movie not checked.
- **The opening movie** (`OPENING.SFD`) plays too: left on the title screen, the game starts it as its attract loop
  after about 50 s; letterboxed, the right picture, 300 pictures every 10 s for more than 2,300 pictures, with sound
  (an `MKSM_AUDIO_WAV` recording has the movie's sound at the level of the title music; not yet checked by ear).
  Not yet seen: `ESRB.SFD` (probably the US build only), `FINAL.SFD`, `END006.SFD`, `END011.SFD` (the endings).
- **Movies play by default now**: `MKSM_SKIP_MOVIES=1` skips them (the override's wrap of the player step), for test
  runs whose pad scripts expect the boot without the Midway logo; the room pass script sets it.

## 2026-12-09 - sound crackle: the mixed data is clean in the menu

- `MKSM_TRACE_AUDIO=1` now also prints, every 5 s, the sound unit's data side (`[mksm-audio] spu2: fetched= repeated=
  holds= hold_timeouts= interrupts=`, from the IOP's debug snapshot, the counters the F1 panel shows) with the frames
  displayed in those seconds (override module, `spu2TraceLoop`).
- Main menu, 4 minutes (Start at 32 s, up or down every 20 s so the attract movie does not start), with
  `MKSM_AUDIO_WAV`: 60.0 frames a second throughout; 1875 blocks fetched and 937 interrupts every 5 s, **no repeated
  block, no hold timeout**; the output ring full (1920-2880 of 2880), no gap, no missing frame. The recording has no
  click-like jump (largest second difference under 5,000 against 15,000-28,000 in the movies' busy sound) in any
  20 s window. During the boot the rate is 39, 53, 55 and 15 (the memory card check), with no music then.
- So the top candidate of the research note (a late feed, repeated ADMA blocks) does not happen in the menu at 60, and
  the data the SPU2 mixes is clean. If the menu still crackles live, the cause is after the recording (raylib's
  stream, the device: candidate 5). A clip of the recording was sent to the owner to compare with the live sound.

## 2026-12-09 - Netherealm room pass; the freeze after Goro's Lair is a debug-menu artifact; save loads

- **Room pass, Netherealm rooms 17-29** (from the unlocked save, `5:17-29`): The Tower, The Living Forest, Warrior
  Shrine, Rooftops, The Ice Falls, Kahn's Arena, Wu-shi Arena, The Armory and Survival 27, 28, 29, 31, 32 load, draw
  correctly (contact sheet checked) and run at 60 frames a second outside the loads. With this every room of the
  debug Map Select has been through a pass.
- **Freeze after Goro's Lair**: any room entered from Goro's Lair through the Map Select (The Tower 3 of 3 runs, The
  Living Forest, Wasteland Map 10) slows to 13 and then 0 frames a second after a minute or two. The host profile
  (`MKSM_PROFILE=host`) showed the game thread in `sub_0031C600` and `sub_0031C520`, with `Load32` throwing on every
  read (address errors caught by the runtime).
- A temporary check of their table (removed again) found it: the character-bank table at `0x6FA978` (15 slots of
  0x18 bytes from `0xA2D580`; +4 the bank's header, +8 its items, +0x14 the owner) keeps slot 10 with a header at
  `0x17B1780` whose item count is garbage, so the walk reads far outside memory. Slot 10 is bank 0, loaded with
  Goro when the Lair starts (`sub_0030A208(0, 0xF)` releases the previous one).
- On a room exit `0x1E04C8` unloads slots 10-13 unless the slot has an owner (`sub_0031BAB8`: +0x14 not zero); owned
  banks are only taken off the load-order list (`sub_0031BCC8`) and stay. Their owners release them: leaving Wu Shi
  Map 06, `sub_0030C190` -> `sub_0030C2B8` released banks 1 and 2 (the enemies) before the exit loop. Nothing
  releases Goro's bank when the Lair is left with Goro alive, so it stays, the next room's data overwrites its memory,
  and the table walk reads garbage. In the game the Lair is only left after Goro is beaten.
- So this is not a recompilation fault: warping out of Goro's Lair with the debug menu leaves a stale bank (on the
  console the same reads would raise an address error). Not fixed; to play the rooms after it, load them from
  another room. Entered from Wu Shi, The Tower and the 12 rooms after it ran without the stale slot.
- **Save-load hang re-tested** (the parent list that looped in 2 of 12 runs on 2026-12-08): 12 runs of the unlocked
  save loading Wu Shi Map 06 (`ROOMPASS_START=save`, no room list, 104 s each), with patches 0071-0073: all 12
  reached the room (map 101 at 59.5-59.6 s, no other map number) and were at 60 frames a second to the end. Not seen
  again; whether 0071 (the heap no longer cut at 0x1F00000) or 0072 fixed it is not proven.
- **The ending movies** (`FINAL.SFD`, `END006.SFD`, `END011.SFD`, 136-226 MB each): played at boot in place of the
  Midway logo, by a temporary switch (removed again) that copied their entry of the movie path table at `0x4D3D00`
  (0 MIDWAY, 1 OPENING, 2 FINAL, 3 END006, 4 END011, 5 ESRB; the paths are built by `sub_00211500`) over entry 0.
  100 s of each: picture right (letterboxed, the scenes change), 30 frames a second throughout, and the sound unit
  fetched 1875 blocks every 5 s with no repeated block and no hold timeout. The sound was not listened to. With
  MIDWAY and OPENING (2026-12-09), every movie on the disc but ESRB (the NTSC rating screen) has played.
- **Extra Map 1** (area 7, the developer test maps): the owner reports that on the console it crashes as soon as it is
  selected, and Extra Maps 2 and 3 load unfinished areas with glitches and enemies falling out of the level. A crash
  there is the game's own; leave the Extra area out of the room passes.

## 2026-12-09 (night) - menu crackle: the voice layer; gaussian interpolation (patch 0074); no sound after the movies

- **The owner listened**: the menu music crackles live, and the recording of what the sound unit mixed
  (`MKSM_AUDIO_WAV`) crackles too. So the fault is in the SPU2 emulation, not in the output to the device (the output
  counters agree: mixed = played, nothing missing, no gap, no overflow, 60 fps).
- **What the menu music is**: the CRI ADX driver streams PCM through core 1's AutoDMA (a 4 KB loop buffer at IOP
  `0x619C0`, halves of two 1 KB blocks; core 0's stream at `0x609C0` carries zeros in the menu) at unity gain (BVOL
  0x7FFF, MVOL 0x3FFF), and SPU2 voices play the rest (instruments, drums), about as loud. In steady state the driver
  only polls (`sceSdBlockTransStatus`, `sceSdGetParam`); it writes no volume.
- **Temporary checks (removed)**: a copy of every fetched block compared with the block's previous pass found no half
  fetched while the driver was still writing it (the refill lands in time). A dump of the fetched blocks
  (`adma1.bin`) is clean in both channels, and the output minus that stream (the voice layer) holds all the clicks:
  4-5 a second once the music starts, sharp onsets of 12 kHz-like oscillation. An older recording also showed a
  right-channel step every 512 frames; a later one did not, so it was not followed.
- **Checked against psx-spx and found right**: ADPCM decoding (shift, the five filters, clamping), the ADSR phases,
  the volume scale (0x3FFF = 1.0), the input volume, the loop flags.
- **Patch 0074 (built, tests pass, not yet heard)**: voices were resampled by linear interpolation between the last
  two samples; the SPU uses a 4-point gaussian over the last four, with bits 4-11 of the pitch counter as the index
  into a 512-entry table. Linear interpolation leaves the images of a sample's spectrum in the output, a crunchy sound
  on pitched instruments and drums. The table comes from psx-spx ("4-Point Gaussian Interpolation"); every set of four
  taps sums to 0x7F7F-0x7F81, as documented. Test: an impulse peaks at the largest tap (0x59B3/0x8000 of it) and
  spreads over the neighbouring frames, a constant keeps its level. 534 runtime tests, the IOP suites (SPU2 10/10) and
  vu1n pass.
- **Open: no sound after the movies.** With the movies playing (the default since patches 0072/0073), the mixed sound
  goes silent right after the Midway logo (about 10 s) and stays silent through the opening movie and the menu
  (4 runs; the holds counter reads 469 every 5 s instead of 938). It is not patch 0074 (the same with 0074 reverted in
  place, and with the old linear math) and not `MKSM_TRACE_AUDIO`. The 2026-12-09 afternoon build played the opening
  movie with sound (recording: sound from about 25 s), so something changed after it; the libsd trace shows both
  streams started and their interrupts on time. With `MKSM_SKIP_MOVIES=1` the menu has music in the mix.
- **Open: the owner heard nothing** in the last run (movies skipped, `MKSM_VOLUME=10`, `MKSM_MONITOR=2`) although the
  mix had music for its last seconds; the device side (the default output device, the volume) was not checked.
- Building note: VS Code's C++ IntelliSense held `ps2_runtime.h` and made `git apply` fail ("unable to unlink");
  applying the patches by hand with retries and recording the tree state (`out\.patched-state`, as `build.ps1`
  computes it) got the build through.

## 2026-12-09 - sound by ear: the menu crackle is gone; the movie sound is exact; PC wording of the text

- **Patch 0074 heard**: on the owner's main screen at normal volume, the menu music no longer crackles, also after
  loading a level and quitting to the menu (which brought the crackle back before). The intro crackled once and not
  in the next run.
- **No sound after the movies: not reproduced.** Both runs of the day played the movies (the default) with sound to
  the end and the menu with music: the holds counter read 935-940 every 5 s, not 469 as in the four silent runs of the
  night. Those runs had `MKSM_VOLUME=10 MKSM_MONITOR=2`; the window on the second monitor is the one difference found
  so far (not followed: the owner went back to the main screen).
- **The movie sound is exact**: the ADX track of `MIDWAY.SFD` (stream 0xC0 of the MPEG program stream: 48 kHz stereo,
  ADX type 3, cutoff 500 Hz), decoded to a reference with a small extractor and compared with an `MKSM_AUDIO_WAV`
  recording window by window (50 ms, the lag and gain fitted per window), matches at gain 1.000 with 67-75 dB of
  signal over residual in most windows; the few flagged windows are quiet ones where the lag is ambiguous (+-1). The
  one run with a crackle in the intro had the boot at 39 frames a second for its first 5 s with the output ring
  emptying (`level=0-2880`): a boot slowdown under the Midway logo, not a decoding fault.
- **The text names the PS2's hardware** ("memory card (PS2) in MEMORY CARD slot %d", "reset/switch off the console",
  "DUALSHOCK(R)2 analog controller"). The English text is in two tables, loaded at boot:
  the system messages (89, loader `0x1CFFA8`, pointer table at `*0x513BFC`, count at `0x4D7D98`: memory card and
  controller prompts) and the game text (1751, loader `0x1CFDD8`, `*0x5E3A68`, `0x4D7D94`; `0x1E7158(id)` returns
  string `id`). Each loader allocates the pointer table and copies every string into an allocation of its own size.
  The override module now wraps both loaders and rewrites 30 system messages and 3 game strings in place for a PC game
  ("Checking save data. Do not close the game.", "Save slot 1", "No controller detected..."); a replacement is never
  longer than the original, keeps the format arguments in order (it drops only trailing ones) and applies only if the
  string still begins with the expected words. `MKSM_PC_TEXT=0` keeps the original text. **Verified in the game**: the
  log reads "system messages: 30 strings reworded", "game text: 3 strings reworded", and the boot shows the autosave
  notice, "Checking save data" and "Loading data" in the new wording. Not yet seen on screen: the prompts that need a
  missing or full card, the controller prompts, the options prompt ("Save option settings?").
  **Coverage check** (a dump of all 1840 English strings): every string naming a memory card, a slot, the console,
  the PS2 or the DUALSHOCK 2 is in the replacement lists; the rest ("Load failed. Data may be corrupted.", "Turn
  save off", "Left Analog Stick") is platform-neutral. Correction to the above: the disc holds five text sets, picked
  by `0x1CFB98` from the language at `0x4E5C08` (cases 0-4), which comes from the system language
  (`sceScfGetLanguage`, through `0x227378`). Upstream's runtime always reports English (`ensureOsdConfigInitialized`)
  and the game has no language option, so only the English set is ever shown; the replacements check the English
  prefix and leave the other sets alone. The ELF's own strings that name the PS2 are library version strings, debug
  source paths and log formats, never drawn. Not checked: text inside pictures (textures).
- **Text packs** (override module, `docs/TRANSLATING.md`). Both loaders read an asset (data pointer at object+8: a
  count, then key, length with the zero, bytes; the system loader skips the key). The wrappers now point that data at
  a copy rebuilt in the runtime's private guest heap (freed when the loader returns) with the pack's strings, the PC
  wording on the English set and the port's own strings appended to the game text (the delete dialog title and the
  Load Game footer, ids 1751-1752), so the game allocates every string itself at any length; the borrowed space of
  system message 2 is gone. `MKSM_LANGUAGE=<code>` reads `Packs/lang/<code>.txt` (or picks a disc set by replacing
  `0x227378`), `MKSM_TEXT_EXPORT` writes the loaded text as a template. **Verified in the game**: the English export
  has all 1840 strings plus the port's, with the PC wording ("30 reworded", "3 reworded"); a test pack replaced the
  autosave notice with a Portuguese text twice as long (the dialog wraps it into six lines), the Load Game footer
  and the delete title ("Apagar o jogo guardado?"; Square opens it, Triangle returns, the save untouched). Glyphs: the
  font has á à â ç é ê í ó ô ú ñ ü ß ¿ ¡, not ã õ « » º ª (drawn as "A"). The main menu and Kontent labels are not
  in the text (pictures). `MKSM_LANGUAGE=fr|it|de|es` was not run yet. Follow-ups in `docs/QOL.md` section 5.
- **`MKSM_RAM_DUMP=<folder>` with `MKSM_RAM_DUMP_AT=<s>,<s>,...`** (override module, temporary, removed at the end of
  the day) saved the 32 MB of EE RAM at those seconds; used to find the text tables and the save screens' state.
- **Save data layout**: `BESLES-53524` (198,876 bytes) is the save buffer
  (`*0x5D5750`) as is: a CRC-32 at 0 (reflected table at `0x4EEA90`, initial value 0, no final xor, over bytes 4 to
  the end; the game's `0x20CC20`, called through `0x1A7B28`), 0x40 bytes of header, the options (0x664 bytes, kept
  live at `0x5D4AC4`), 0xC84 bytes, then 9 save slots of 0x5430 bytes from offset 0x1328. Slot `i` (1-based) is
  `0x1DA850(i)`; word +0x84 is 1 when used; an empty slot is all zeros with -1 at +0xD8 (`0x1A6680` builds them).
  The Load Game screen's selected row (0-based) is `0x5CA3BC`; its Accept action is `0x130470` (loads slot row + 1
  with `0x1DAA18`).
- **Deleting a saved game** (override module): on a PS2 the console's browser deleted saves. Now Square on the Load
  Game screen deletes the highlighted saved game after the game's own No/Yes dialog, titled "Delete saved game?",
  and the footer reads "Cancel / Select / [Square] Delete / Accept". How the front end works (found by reading the
  code): each screen is a C++ object (virtual table at +0x38; +0x14 next screen, +0x18 transition, +0x34 row, +0x3C
  entry delay); the screen stack is at `0x755C98`; the top screen's input handler is called with the front end's
  repeat and pressed words (`0x5C3F60`, `0x5C3F64`; active-high, Square 0x80, Cross 0x40, Triangle 0x10; the pad
  manager at `0x6B4630` keeps held/pressed/released/repeat words per port). Load Game is `0x5CA388` (input
  `0x12F728`, rows `0x12EC00` rebuilt from the save buffer every frame, footer `0x12E760`); Cross on a used row
  opens the dialog `0x5CA3C8` (input `0x1306B0`, option list at +0x0C whose +0x0C is 0 No / 1 Yes) titled with game
  text 1438. The wrappers turn Square into that Cross (with the row's +0x88 flag cleared, which would pick another
  dialog), swap text 1438 for the title while the dialog is open, answer the dialog's Cross/Triangle themselves (Yes
  deletes, both return to the list as the game's No does), and swap text 1480 ("{ } Select") for "{ } Select  * Delete"
  while the footer draws ("*" is the font's Square glyph, "|" Circle). The new strings use the allocation of system
  message 2, whose reworded text is the same as message 1's (its entry now points at message 1). The deletion
  clears the slot (zeros, -1 at +0xD8) in the save buffer and in `mc0/BESLES-53524/BESLES-53524`, recomputing the
  CRC, through a temporary file flushed to disk and renamed over the save; the rest of the file is kept as it is.
  Wrapped functions are wrapped at their resume entries too (a suspended call resumes there), and the work after a
  call is done when it returns to its caller. **Verified in the game** (on a copy of the save, restored afterwards):
  Square on Scorpion's row opens "Delete saved game?"; Yes empties the row at once and logs "saved game 1 deleted";
  the file stays 198,876 bytes with a valid CRC, slot 1 empty (zeros and the -1), slot 2 (Kung Lao) untouched;
  Square then Triangle, and Square then Cross on No, leave Kung Lao. Deleting both saved games in turn (the last
  one included) logs "saved game 1 deleted" and "saved game 2 deleted", leaves the Load Game list empty (all nine
  rows Empty) and the file 198,876 bytes with a valid CRC and no slot in use. With no save folder at all, the boot
  shows the reworded "No MKSM save data found. Do you wish to create save data and save now?". Not tried: starting
  a new game and saving after deleting everything; the "Save option settings?" prompt (leaving Options without a
  change does not ask).
- **Room re-pass, second batch** (`fullB 2:0-9 3:0-11`) was stopped before the end to free the machine for the
  runs above; fullB and fullC are still to run.
- **Room re-pass on the current build, first batch** (`roompass.py fullA 0:0-16 1:0-6`, from the save): the 17
  Tombs rooms and 7 Wasteland rooms load and draw correctly (contact sheet checked; one Game Over where the idle
  character died in a fight) and run at 60 frames a second outside the warps' loads.

## 2026-12-09 - the project is called Wu Shi Recomp

- The repository is `joaodvalexandre/wushi-recomp` (was `warrior-shrine` for a few hours and `mksm-ps2-recomp` before; GitHub redirects the old addresses). "Wu Shi" is the name of the game's first area and means warrior. The game is
  called MKSM in the README, the docs, the window title and the Discord presence text, so the project name carries no
  trademark of the game. The `MKSM_*` environment variables, the `mksm-*` log tags and the `patches/` files keep their
  names (renaming them would break scripts and the patch series). The disc image file name in the log and the override
  registration label in `src/mksm_overrides.cpp` still spell the full title and were left as they are.

## 2026-12-09 (cloud) - save tool (`tools/save_tool.py`)

- Wrote `tools/save_tool.py` (Python 3, standard library): `info`, `verify`, `fix-crc`, `delete <n>`, `backup`. CRC is
  `~zlib.crc32(data[4:], 0xFFFFFFFF)`, checked in a test against a bitwise copy of the game's routine
  (`saveDataCrc`). Every write makes `<file>.bak-<time>` first and renames a temporary file over the save; it refuses
  files that are not 198,876 bytes, empty slots and slots outside 1-9. `delete` clears like the game (zeros, -1 at +0xD8).
- Tests: `tools/tests/test_save_tool.py`, 12 tests on synthetic files, all pass on Linux. No real save was used.
- Layout check: 0x1328 + 9 * 0x5430 + 4 = 198,876, so 4 bytes trail the last slot.
- Inferred, not verified: `info` prints word +0xDC as the Progress percent (a guess); Player, Level and Time columns
  are not decoded (offsets unknown). Experience, max health, fatality level and upgrades use the notes' offsets.

## 2026-12-09 (cloud): text pack checker, task 15

`tools/text_pack.py` (`check <pack> [--base <template>] [--strict]`, `diff <old> <new>`), Python 3 standard library
only, with 27 tests in `tools/tests/test_text_pack.py` on synthetic packs (all pass on Linux, Python 3). Its parser
mirrors `loadTextPack` / `decodePackValue` by reading the source, quirks included: a 3-byte UTF-8 sequence cut at the
end of a value is read as a 2-byte one, a truncated lead byte stays a Latin-1 byte, continuation bytes are not
validated, `\x` with fewer than two hex digits and unknown escapes stay literal. Findings for task 16 on the way
(not changed): the game's loader never rejects an unknown `[port]` key (the checker warns), a number is accepted up
to 65535 even past the base's count, and a duplicate id silently keeps the last one. Not verified: that the checker
and the game agree on a real pack (no game text here); the missing-glyph list is from the notes above, the
length-warning thresholds (1.5x + 16 characters) are a guess.

## 2026-12-09 - cloud: second-monitor silence, research only

Task 14. Read `placeWindowLoop`, `startVolume`, `InitAudioDevice`, the SPU2 output ring and the IOP thread's clock in
the patched tree; nothing run (no device, no monitor). Certain from the code: `MKSM_MONITOR` only calls `SetWindowPos`;
`MKSM_VOLUME=10` is a -20 dB master gain after the ring; the device is the default one chosen at `InitAudioDevice()`;
the SPU2 and IOP clocks never read a refresh rate; a dead device gives full-rate mixing on the host clock, not halved
holds. 469 holds is exactly half of 938 (one block interrupt per 256 frames), so either half the frames or half the
interrupts. Best candidate: the movie/menu streams starve because the game thread is slower with the window on the
second monitor; then the quiet or sleeping monitor endpoint, then the volume, then a confound with that night's build.
A four-run table (monitor x volume) and the logs to read are in `docs/research/2026-12-09-second-monitor-sound.md`.

## 2026-12-09 (cloud) - release support research (task 17)

- Research only, no code, nothing run: `docs/research/2026-12-10-release-support.md`. It lists every PAL-specific
  address and expected word in `src/mksm_overrides.cpp` by feature, the ELF name/entry registration, the build
  scripts, `config/recomp.toml` (1,661 addresses), and the VU image files, and proposes a per-release address table
  (one runner per release, release picked by an ELF hash, config per release directory).
- Findings from the code: the PAL-minus-US offset is `0x2D0` for the debug handler's code (`0x1AB150` vs `0x1AAE80`)
  but `0x2F0` for the pause-menu table (`0x4C72C8` vs `0x4C6FD8`): it is not one constant. The VU image hashes cover
  the 16 KB sent, i.e. the program plus whatever follows it in the ELF, so they differ per release even for
  identical microcode.
- Public sources: US `SLUS-21087` (+ Greatest Hits `SLUS-21087GH`), PAL `SLES-53524`, German `SLES-53525`; no Japanese
  release and no demo disc found; Australian release assumed to be the PAL disc. Release dates disagree between
  sources. Redump, MobyGames and GameFAQs pages could not be read from the cloud. Whether the Greatest Hits and
  German ELFs equal the others is unknown: it needs a hash of the discs.

## 2026-12-09 (cloud): wrapping a function with its resume entries, `patches/0075`

- Cause of the late "after" code (found by the review): the generated function table has a slot for every
  instruction; a function suspended at a call is resumed through the slot of the instruction after the call, which
  still holds the original generated function. `replaceFunction(start, ...)` replaces one slot only.
- Added `PS2Runtime::replaceFunctionWithResumes(start, end, wrapper, &original)`: replaces the slot at `start` and
  every slot in `(start, end)` that holds the same function, returns the number of slots replaced (0 when nothing
  was done), and reports the original without `lookupFunction`'s dispatch-history side effect and its error log.
  It is the same logic as `installGuestHook` in `src/mksm_overrides.cpp`.
- Test (`ps2xTest`, PS2RuntimeInterrupt): a function suspends in a VSync wait with `pc` at its resume entry; after
  the call the wrapper runs at the start and again at the resume, and its after code runs once; the next function
  is untouched. ps2x_tests 538/538, the three IOP suites pass on Linux. `src/` is not changed (needs the game).

## 2026-12-09 (cloud): text pack review and `src/text_pack.h`

Cloud task 16. The text pack parsing (`decodePackValue`, `encodePackValue`, `trimmed`, `discLanguageIndex`, and the
parser half of `loadTextPack`) moved byte for byte into `src/text_pack.h` (`namespace mksm_text`, messages through a
callback, same texts); `loadTextPack` keeps the file read and the log line. `tools/tests/text_pack_test.cpp`, 51
checks, passes on Linux (g++ 13, `-Wall -Wextra` clean). Findings (UTF-8 not validated, `\x00`, backslash before a
non-ASCII character, unknown `[port]` keys and duplicate ids unreported, UTF-16 and CR-only files) are pinned as
QUIRK tests and written up in `docs/research/2026-12-09-text-pack-review.md`; no behavior changed. Bounds of the
asset rebuild and of the export were checked and are sound. Not built on Windows: `mksm_overrides.cpp` with the new
include is untested there.

## 2026-12-10 - the rename and the cloud runs of 2026-12-09 merged, checked on Windows

- **Merged into `vu1-native`**: `rename/warrior-shrine` (the project is Wu Shi Recomp, the logos in `assets/`) and
  the cloud branches of tasks 12 to 17: `tools/save_tool.py`, `tools/text_pack.py`, `patches/0075`
  (`replaceFunctionWithResumes`), the text pack parser in `src/text_pack.h`, and the research notes on the
  second-monitor silence and on release support. The documentation conflicts (sections appended at the end of the
  same files) kept both sides.
- **The Visual Studio Build Tools updated themselves during the session** (MSVC 14.51 removed, 14.52 installed): the
  quick build's CMake cache pointed at the removed compiler, so it was configured again and everything rebuilt (21
  minutes). The patch series also failed half way three times with "unable to write file ... Permission denied" on
  headers just written (another program opening them; not the editor's IntelliSense, turning it off did not help):
  `scripts/build.ps1` now applies the patches to the index and writes each patched file once, with retries, and
  retries the time stamp step too. The resulting files were the same as before (95 unchanged, their stamps kept).
- **Verified on Windows**: all tests pass with the new compiler (ps2x_tests 535/535 with 0075's test, the IOP suites,
  the iop bench cases, vu1n_tests 44 cases), the Python tool tests (39). In the game: the English export is byte for
  byte the one of 2026-12-09 but for the renamed header line (so moving the parser to `text_pack.h` changed nothing);
  the test pack loads, the window title reads MKSM, Square on the Load Game screen opens the translated delete
  dialog, nothing was deleted (the save compared equal to its backup). `tools/text_pack.py check` on the test pack
  reports the missing ã/õ and the long string. `tools/save_tool.py info` on a copy of the owner's save: CRC valid, two
  saved games; word +0xDC reads 3 and 7, the Load Game screen shows 3% and 7%: it is the Progress percent (the tool now
  says so).
- Not done yet: the override module still uses its own `installGuestHook` rather than 0075's
  `replaceFunctionWithResumes`; the second-monitor runs the research note asks for.

## 2026-12-10 - PC settings inside the game's menus; the menu labels in the font

Verified in the game (quick build, English, screenshots every 1-2 s with `PS2X_SHOT_DIR`, pad scripts):

- **Pause menu, Game Options**: seven PC rows after the game's six (Aspect Ratio, Scaling, Deinterlace,
  Super-sampling, Progressive, Skip Movies, Language). The list is drawn through a six-row window that follows the
  cursor: the list draw `0x1981A8` is wrapped, and for the descriptor `0x4C7F28` the row table (`+0x54`), the cursor
  (`+0x6C`) and the row count it places (`+0x64`, set to 6; with the table's count the first slot showed junk) are
  swapped for the call. Left/Right change a value (aspect 16:10 logged by `[mksm-aspect]`), Accept writes
  `settings.ini`, Back restores; values are drawn with `0x2F53A0`, the description box shows the row's name.
- **Front end, label pictures**: the Flash clips draw each shape through `0x22F510` (one bitmap, n triangles, straight
  into the GIF packet; `docs/research/2026-12-10-frontend-labels.md`). The bitmap's CRC (from the clip's CRC
  section, the game's texture-cache key) identifies a label; `MKSM_TRACE_LABELS=1` logged the English ones, and they
  equal those OpenShao catalogued for the Xbox release (same assets), whose lists for the five languages are used.
  A label shape is given 0 triangles and its word is queued with the font draw `0x2F5778` (text in `t0`; the third
  argument is a grey level, or minus a packed `0xAARRGGBB` colour; vertex colours are modulated, 0x80 = full) at the
  picture's box and fade, with a dark red-brown glow and a shadow; titles gold. Calibrated against screenshots of the
  pictures (`MKSM_FONT_LABELS=0`): rows scale 1.17, titles 1.8. The font call can return to the dispatcher before it
  is done (15 of a few thousand calls): host calls now resume the function until it returns.
- **Front end, Options**: a fourth row "PC Settings" under Gameplay (the clip's star moved to it by shifting the
  element matrix `0x4F45D0` for the star's shapes, the highlighted row dimmed); Cross opens a page with the same PC
  rows in the menu's style ("PC Settings" title, `< value >` on the selected row, values at x 0x1A5 as the Audio
  page's; replaced later the same day by the game's own layout, below). The Options update `0x136560` is wrapped: while the row or the page has the input its pad words are
  cleared for the call; leaving the row gives the game the Up or Down that puts its cursor on Gameplay or
  Brightness. Cross (since, at the user's request: Square "Save", Triangle "Cancel" in the page's own footer, Cross
  steps the value forward) saved `aspect = 16:10` to a test `settings.ini` (`MKSM_SETTINGS`), Triangle restored 4:3 and
  Deinterlace On. Not checked yet: other languages and text packs, the Kontent pages and the select screens' titles
  in the font, a gamepad by hand.
- The pad script's default hold is now 0.08 s (0.25 s repeated in the menus).
- **PC Settings page in the game's own layout** (later the same day, at the user's request "look exactly like the
  other parts of the options"): the page is the game's Gameplay page (Cross on the PC row gives the game its Cross on
  Gameplay, so the clip plays its open and close animations; the Options overlay `0x135F88`, which draws the Gameplay
  values and footer, is skipped while the page is open or closing). Its three row labels are given 0 triangles and the
  PC rows are drawn in the font at the native row size and step, four at a time as on the Audio page: the window
  scrolls with the cursor, the font's arrows `{` `}` mark rows above and below. The values sit in the page's blue value
  boxes (untextured shapes, `crc 0`, `x >= 300`), grey 0x7F selected / 0x50 the others, scale 0.9, as the game's
  values; the fourth box is the third one drawn again one step lower (`0x22F510` called a second time with the same
  arguments and the element matrix moved). The clip's highlight states `0x14 + row` are played for the first three
  window rows; the selection marks are moved for the fourth and for the PC row of the top page by shifting the element
  matrix's Y (`0x4F45D0 + 20`, twips) for the shape: the star `54811410`, the small sparkle `00017E4A` and the curl on
  the side bar `59FB5186` (first thought to be the top medallion; it slides along the bar with the selection). The
  big sparkle is the same `00017E4A` drawn by a clip of its own after the screen render: it stays by the row where it
  was when the page opened, so it is moved from the row it is nearest to, not from the highlighted row (it showed one
  or two rows above the selection). The side bar (hooks `4599E8C7`, bar segments `71960991` scaled, bottom medallion
  `49B7A657`) is stretched one row on the top page and two on the page (the Gameplay page's bar is shorter, and the
  down arrow needs room). Footer "~ Cancel", "= Change", "* Save" with the game's footer calls. Verified in
  screenshots every 0.5 s: open and close animations, the four-row window scrolling to Progressive, the star, the
  sparkles and the curl on the selected row on both pages, Cross changing a value. `MKSM_TRACE_LABELS=2` dumps every
  shape of every Options frame (`[mksm-labels] frame ...` then one line a shape, ` outside` for shapes drawn after the
  screen render while the PC row or page is active).
- **The PC Settings labels flickered when the selection moved, and had no hover animation** (fixed 2026-12-11, the
  user confirmed). Not the font queue: `0x37E878` keeps at most 127 strings (count at `0x6CC350`) and 0x3F00 bytes
  of text a frame (it copies each string), and the Options frames queued at most 57. The cause: the PC rows took their
  alpha from the brightest of the clip's rows. The clip's hover (per-frame dump, `MKSM_TRACE_LABELS=2`) drops the row
  left to 38 at once and ramps the new one 38 -> 127 in six steps over twelve frames, while the star shape (the
  streak behind the label) widens and flares and the sparkle bursts; so at each move every PC row dipped and came
  back. Now each PC row has its own highlight level ramped as the clip's (dropped at once, 1/12 a frame up), scaled
  by the page's fade taken from the least of the clip's row alphas (an idle row's, so the ramp does not move it); the
  values' grey follows the level. Entering the PC row plays the top page's highlight state again (states 1, 3, 4 for
  rows 0-2) and every move on the page plays `0x14 + row` again, also for the fourth window row and when the window
  scrolls, so the streak and the sparkle animate on the row the star is moved to. Verified in screenshots every 0.1 s.
  A value wider than its box (`On (next start)`) is scaled down to fit.
- **The game's icon** (2026-12-11, the user's request: the colour logo, not the black or white one):
  `tools/make_icon.py` writes `assets/icon.ico` (16 to 256 px, Lanczos) from `assets/logo-1024.png`;
  `scripts/app-icon.cmake`, passed by `scripts/build.ps1` beside tools/vu1gen's hook as
  `CMAKE_PROJECT_PS2Runtime_INCLUDE`, adds a resource script `GLFW_ICON ICON "<icon>"` to `ps2EntryRunner` (no patch;
  not a C++ source, so the unity batches do not move). GLFW 3.4 in raylib 5.5 (`win32_window.c`) loads `GLFW_ICON`
  from the executable for its window class. Checked: Explorer's icon of the executable and the window class icon
  (`GetClassLongPtr(GCLP_HICON)`) are the logo.
- **PC settings applied live** (2026-12-11, the user's request: no restart for a setting to take effect). Super-sampling
  and progressive: `patches/0077` adds `GS::setPictureSettings(samples, progressive)`, forwarded through the threaded
  GS backend to paraLLEl-GS, which is now created with `GSOptions::dynamic_super_sampling` (sample memory for the
  largest rate, so the rate changes with `set_super_sampling_rate` without recreating it) and reads the progressive
  flag at each vertical blank; test "picture settings reach the raster backend, also through the threaded GS
  backend". Skip movies: the player step's wrap is always installed and reads an atomic flag. In the front end's PC
  Settings page the value steps Off, 2x, 4x, 8x, 16x without "(next start)", at 60 frames a second (a few frames lost
  at each change); in a level, the pause menu's Super-sampling row stepped Off, 2x, 8x and the 3D went on. The user
  confirmed by eye that the picture sharpens when the rate is changed while playing. Still at the
  next start: the language (the text is loaded at boot and the menus keep pointers into it).
- **Boot message boxes removed** (2026-12-11, the user's request: no text at the start; the game's saving is
  unchanged). The memory card start-up `0x218EA0` calls `0x216EE0`, which only builds the dialog of system message 81
  ("... uses an Autosave feature ... Press X to continue", `0x2F9808`) and returns; the boot's checks then build
  "Checking save data" (`0x217508`, message 48) and "Loading data" (`0x2171E0`, message 20) again every frame while
  they run (about 240 and 180 frames, `MKSM_TRACE_DIALOGS` trace since removed). No caller uses what the builders
  return. The override replaces them with a return, at boot and on Load Game (the user asked for both): the checks still
  run, only their boxes are not drawn. Load Game now keeps the main menu up for about 2 s, then shows its list. The boot now goes
  from black to the legal screen and Press Start at about 8 s (screenshots every second); Load Game opened with no
  box. With the notice only removed, a saved game
  loaded into its level. Writing a save is not checked yet. `MKSM_BOOT_MESSAGES=1` keeps all three boxes for the
  older pad scripts.
- **Startup log spam removed**: the hook installs looked up every address of a wrapped function to find its resume
  entries, and `lookupFunction` logged "No exact recompiled function" for each address without one (2,681 lines at
  boot). They use `replaceFunctionWithResumes` (`patches/0075`) now, which does the same quietly: 0 lines.
- **Music crackle, measurements** (2026-12-11; the user hears crackle after a slowdown, on louder and higher notes).
  `MKSM_STALL=<start>:<length>[:<every>]` (seconds, new) sleeps the game thread 40 ms at each vsync wait (`0x24D050`)
  inside the windows, about 20 frames a second, to reproduce a slowdown. A 5-minute front-end run (moving through
  Options and its pages, Load Game, Kontent; `MKSM_STALL=60:1:45`, `MKSM_TRACE_AUDIO=1`, `MKSM_AUDIO_WAV`): the
  `[mksm-audio]` lines show `repeated=0 hold_timeouts=0 missing=0 gaps=0 discarded=0 overflowed=0` throughout, ring
  level 1920-2880 of 2880 frames also in the slow seconds, fps 42-50 in the 5 s lines that hold a stall. The WAV (what
  the SPU2 mixed, written as it enters the output ring) has no sample at full scale (peak 14268), no clicks beyond
  a periodic jump every 3.38 s that matches the music's beat, and no rise of the energy above 12 kHz after any stall
  (2-170 ppm, the peaks at menu sound effects). The user heard crackle during that run. So the mixed sound and the
  ring are clean: the crackle is added after them (raylib's stream mixing, miniaudio, WASAPI or the device). The game
  used about one core of 16 in the menu. Next: a loopback recording of the device output (Audacity, WASAPI loopback)
  against the WAV, to see where the crackle starts.
- **The output was spread over 7.1** (2026-12-11). A WASAPI loopback capture of the default device (a 7.1 headset,
  48 kHz, 8 channels) during a 2-minute front-end run with `MKSM_STALL=40:1:30`, aligned with `MKSM_AUDIO_WAV`: the
  front left channel is the mixed sound times 0.687 (raylib's centre pan gain) with a residual of 0.5 %, one alignment
  for the whole run (no frame lost or added, also in the slow seconds). So nothing the port does adds crackle before
  Windows. But miniaudio (inside raylib) converted the stereo to the device's 8 channels with its default
  "rectangular" mixing: the centre was left plus right (correlation 1.000, 0.88 of the front level), the sides 0.50,
  the backs 0.25, which the headset's virtual surround processes again; other games leave stereo in the front pair.
  `patches/0078`: the runtime's CMake adds one line to raylib's device configuration after FetchContent (miniaudio's
  `ma_channel_mix_mode_simple`; the build stops if the line it follows is missing). Loopback after it: sound in the
  front left and right only, the six other channels silent. `PS2X_AUDIO_UPMIX=1` keeps the spreading. Whether the
  crackle the user hears is gone is for the user's ears (the captures were clean before too).
- **The crackle was the right channel slipping again, now fixed in the override module.** The measurements above
  looked at the left channel only. The user found the crackle in the right channel of a 5-minute recording (vertical
  lines in its spectrogram from 2:06). Comparing both channels of the `MKSM_AUDIO_WAV` recordings with the decoded
  menu track (`GAMEDATA.WAG` at 0x11900800) showed that the right channel jumps +8192 frames (one 16 KB ring lap, 0.17 s)
  against the left, then clicks at every refill until the music restarts. It happened about once every few minutes,
  mostly around returns to the main menu, and also with `PS2X_IOP_THREAD=0`. The EE's server step ran 60 times a
  second with no gap. A temporary trace (`MKSM_TRACE_ADX`, removed) saved the IOP mailbox at 0x125440 at every server
  step: a count at +0, then 16-byte entries from +0x10 (`flag, SJ object, IOP ring address, size`). The driver writes
  them (flag 0x100, IOP SJ objects 0x66F68 left, 0x66F7C right) to list the played part of each ring, and the EE answers
  in the same place (flag 0, EE objects 0x54DD68 / 0x54DD7C) with the transfers that refill them; IOP rings: left
  0x12E880, right 0x132980, 16 KB each. In the run that slipped at the user's frames 7500 and 10000, the EE once
  answered with the left channel only (count 1, 129.9 s); from 134 s the driver's right-channel entries left the
  0x200 grid (0x340, 0xC0, 0xBC0 bytes), the state in which playback overtakes the right ring's writes. The cause is
  in CRI_ADXI (disassembled from the IRX, base 0x51E00). The refill (+0x5298, thread +0x5530 at priority 39) hands
  back each channel's part, left then right (`GetChunk(0x200)`, `PutChunk`), without a lock. The mailbox is built by
  the per-vblank thread (+0x88, through +0x1234, +0x90DC, +0xE14) under the driver's interrupt lock (+0x6558 / +0x65A4,
  a nested `CpuSuspendIntr`). A vblank that wakes that thread between the two handbacks sends a reply with only the left
  one. Patch 0060 had closed one way into this (a time-slice switch); the vblank wake is another.
- **The fix**: at the first server step the override module checks CRI_ADXI's code in IOP memory, writes a
  12-instruction stub (in memory from `allocateIopMemory`) that calls the refill between the driver's own lock and
  unlock, and points the refill's two call sites (+0x5474, +0x55BC) at it. The scheduler already keeps a thread that
  suspended interrupts on the CPU (patch 0049), so the vblank thread runs after both handbacks. If the code is not
  where expected, the log says so and nothing is changed; `MKSM_ADX_REFILL_LOCK=0` leaves the driver as it is.
  Verified: the same 5-minute menu script (Options pages, Load Game, returns to the main menu) without the fix had
  2 lap slips and 17 mailbox snapshots with unequal left and right parts. With the fix: 0 lap slips (the slip check's
  only other change, 726 frames at 82 s, appears in both runs and is a screen change it does not follow), 0 unequal
  snapshots, the SPU2 counters clean. The user listened to the run and heard no crackle. `MKSM_STALL`'s single hook
  (`0x24D050`) does not run in the menus (their loops call `sceGsSyncV`, a runtime function the generated code calls
  directly), so the slowdowns of these runs were the game's own loading hitches.
- **The save checks no longer wait for a console card** (the user asked for saved games "always loaded, for faster
  loading"). A temporary trace of the game's libmc calls (removed) showed that the runtime answers every card call at
  once (the card is the folder `game/mc0`), and that Load Game's check still took 0.85 s with the main menu standing
  still. The card code (0x2184F8, 0x218A40, 0x219A88, 0x219C00, 0x219F78, 0x21A370, 0x21A768, 0x21B290) waits 10
  vertical blanks before each step (`for 10: 0x24D050`, call sites 0x218AB8, 0x219B30, 0x21A028, 0x21A0B8, 0x21A418,
  0x21A4A4, 0x21A850, 0x21B2C8), and its box loops keep the box up for at least 60 frames, building it and presenting
  the front end's frame 0x319CB8 (calls 0x218578 ... 0x21EBA4; 0x319CB8 is also the front end's every-frame draw, from
  0x1291BC, so it is skipped only from those calls). With the boxes hidden (`MKSM_BOOT_MESSAGES`), the override module
  skips those waits and frames by their call sites. Measured (card trace, screenshots every 0.25 s): Load Game's card
  steps went from 33.667-34.351 s to 33.519-33.534 s, the frame counter kept 60 a second through the press, and the
  boot's check from 0.70 s to 0.05 s. `MKSM_BOOT_MESSAGES=1` keeps the boxes and the waits.
- **Continue on the main menu** (the user's request and layout: the rows move down one step, Continue above Single
  Player, the side bar longer, Continue greyed out with nothing to continue). The main menu (screen 0x5CA578, update
  0x135528, row at +0x34, six clip highlight states, labels drawn in the font by CRC) was mapped from the code by a
  background agent (`docs/research/2026-12-10-main-menu-continue.md`). Continue is a virtual row as PC Settings is in
  Options: the shape hook draws the six rows one row step (28 px) lower and moves the star, its streak and the curl
  with them, stretches the side bar's lower half down by the step, and draws "Continue" (game text 420) where the clip
  draws Single Player. The cursor reaches it with Up from Single Player and Down from Kontent; while it is there the
  game's update sees no input. Cross gives the game a Cross on its Load Game row (it reads the card, rebuilds its
  unlock lists and asks for the Load Game screen with `0x377FD8(this, 0x5CA388, 2)`); right after the update, that
  request is turned into the front end's exit with the load callback (`this+4 = 0x130470`, `this+0x18 = 3`, what
  `0x377FF0` does from the Load Game dialog's Yes), with the slot's row at 0x5CA3BC and port 0 at 0x5CA3F4. The slot is
  the last one loaded (0x1DAA18) or saved (0x1D2618), kept in `continue.txt` beside `settings.ini`; without it, the
  one-player save with the most play time; Ko-op saves are left out. Verified: the row and the layout on screen,
  Up/Down to and from it, Cross loaded saved game 2 (the longer of two saves) into Wu Shi Map 06 and the game played on.
  Not verified yet: the greyed state (a run without saves) and the slot recorded by a save. `MKSM_CONTINUE=0` leaves the
  menu as it is.
  Reworked the same day (the user saw the cursor jump to Load Game): Cross on Continue now gives the game no input and,
  after its update, runs what the Cross prologue (0x135828) and the Load row (0x135A34) do, called from the override:
  `0x12ADD0`, `0x374D40(0x5C2520)`, `*0x4AEF00 = 0`, the accept sound, the card read `0x1A72E8` and `0x1A7B78` (result
  at 0x4AFE8C; on failure `0x1A7408(0x1A72D8())` and the error sound `0x12ACB0`), the unlock lists `0x13AB20`,
  `0x13ABF0`, `0x13ACC8`, `0x13AD88`, the select animation of row 0 (state 7, where Continue is drawn; the Load row's
  is 0xD), `0x12A9D0(0x34, 0x85, 0x1A)` (the Load background) and its sound `0x12ABA8`, then the exit with the load
  callback as before. The game's cursor stays on row 0. The host-call helper resumed generated code at most 4096
  times: the card read's checksum (0x20CC20) returns to the dispatcher once per byte of the 198 KB file, so the limit
  is now 2^24. During the close the clip's row-0 label is drawn as "Continue". While Continue is highlighted, the
  slot's character (game text 0x67C + slot word +0xCC, as `0x1E7130` names it on the Load Game list) and progress
  (+0xDC, percent) follow it at three quarters of the size. Load Game is greyed and skipped by Up and Down while no
  slot is used (the game never greys it; with no save it opens an empty list), and deleting the last saved game sends
  Load Game back to the main menu (Triangle injected) with the cursor on Single Player and its highlight played again.
  Verified with screenshots: Continue loads saved game 2 with the cursor on it and the game's own close and Load
  background (the game's Load close piles the labels up at the hook the same way); without saves Continue and Load
  Game are greyed and skipped; both saves deleted in a row return to the menu on Single Player.
- **Quit Game on the main menu** (the user's request). A second virtual row, one step under Kontent (port string
  `label_quit_game`): the side bar's lower half now moves down two steps; while it has the cursor the game's cursor is
  on Kontent (its label idle, the star one step lower). Cross plays the accept sound and calls the runtime's
  `requestStop()`, the same exit as closing the window. Verified with screenshots: Kontent, Quit Game, Continue and
  Single Player in both directions, and the game closing on Cross. Removed with Continue by `MKSM_CONTINUE=0`.
  Then a confirmation (the user's request): Cross opens Load Game's No/Yes dialog (0x5CA3C8) as Load Game opens it
  (0x12F858: accept sound, entry delay -1, `0x377FD8(this, dialog, 2)`, `0x131148(dialog)` builds the No/Yes list,
  No chosen). Its title is game text 1438 ("Load Game", also the main menu's Load Game row), read at draw time: it is
  swapped for the port string `quit_title` ("Quit the game?") only around the dialog's render (0x377EB8 with the
  dialog), so the box keeps its title through its close animation and the menu's row keeps its own. Yes calls
  `requestStop()`; No or Triangle sends the dialog back to the main menu (`dialog+0x14 = menu`, `+0x18 = 1`, the menu's
  transition 0 and entry delay 1) with the cursor on Quit Game. While the box is up the game draws the main menu's clip
  under it outside the menu's render (and outside the dialog's): the rows are recognised by their labels then too, so
  they keep their places, with Continue and Quit Game drawn right after Kontent, under the box.
  Also: the main menu starts on Continue when a saved game can be continued, unless it comes back from one of its own
  screens (its transition was 2, forward); the save's area joins Continue's details (slot word +0xC8, the map, named
  by range as `0x12E528` does for the Level column); while the delete box is up the title at the top of the screen
  reads "Delete Game" (port string `delete_screen_title`, drawn in place of the title label; with the label pictures
  kept, `MKSM_FONT_LABELS=0`, the picture stays).

- **Window title and frame panel** (2026-12-10, the user's request, start of the frame-rate work, `docs/QOL.md`
  section 2). The window title is "WuShi Recomp" alone: `patches/0079` adds `ps2_frame_counter::plainTitle()`, which
  the override sets, and the window loop then sets the name once instead of the frame counter twice a second. The same
  patch keeps the host time (steady clock) of the last 511 displayed frames (`noteFlipTime` at each counted flip in
  `noteVBlank`, `recentFlipTimes` to read them; test in `ps2_memory_tests.cpp`). `MKSM_FRAME_INFO=1` draws a panel in
  the window's top right corner from the overlay (`src/z_settings_menu.cpp`, `frame_info`): the game's displayed frames
  in the last second and their worst interval, the window's (raylib's frame time), and a graph of the last 180
  intervals of each with 16.7 and 33.3 ms marked; "(no new frame)" when the game has not flipped for 250 ms. F3 hides
  it. A diagnostic of this phase, to be removed after it. First reading, the first level after Continue: game 60 fps
  (worst 18.0 ms), window 60 fps (worst 16.7 ms). The window's spikes come from clicking or dragging the window, which
  stops the window loop in Windows' move/size loop (seen by the user).
- **Frame generation, tried and dropped; the window paced to the game instead** (2026-12-10). The user asked for more
  than 60 frames a second with the game kept at 60 (its speed is tied to its frame rate) and picked frame generation
  for a 144 Hz monitor. Built: a presenter hook in the window loop (the picture drawn by the override) and a generator
  in raylib/OpenGL shaders: each new game picture copied, reduced to brightness at 1/2, 1/4 and 1/8, block matching
  coarse to fine both ways (5x5 then 3x3 patches, the coarser vectors as guesses, half-pixel refinement, a small cost
  for moving so that still parts stay still), and at each window frame the picture at phase t between the last two,
  each pixel taking the forward, backward or still candidate whose two ends agree best, the nearer picture where they
  disagree. Result: 143 fps on the 144 Hz monitor, game 60, the shaders compiled at once; the user saw many glitches
  (the front end, the blinking "Press Start", the levels) and chose to drop it (other options offered: switching it
  off on menus and mismatched pictures, a fixed 2x at 120 fps, motion vectors from the GS draws). The code was removed.
  In its place `patches/0080` paces the window to the game: with `ps2HostPaceToGame()` (set by the override,
  `MKSM_PACING=timer` keeps the old way) the loop waits for the game's next vertical blank (at most 50 ms), presents
  with vertical sync and no frame cap. Before, raylib's 60 Hz timer drifted against the game's 59.94 Hz (a frame shown
  twice or skipped every ~17 s) and the picture could tear. Measured with `MKSM_FRAME_INFO`: menu game 60 / window 60,
  the first level game 60 / window 61, the window's intervals alternating about 14 and 21 ms (two or three refreshes of
  the 144 Hz monitor, worst 21.8 ms), as expected without variable refresh.
- **Frame-rate limit (2026-12-10).** The user asked for a settings row limiting the window to 60, 120 or the monitor's
  refresh rate (then 240 to test). `patches/0080` grew `ps2HostFrameCap()` and `ps2HostVsync()`, used when the window
  is not paced to the game: the cap goes to `SetTargetFPS`, vertical sync stays on unless the cap is above the monitor's
  refresh rate (`GetMonitorRefreshRate`), where it could not be reached. The setting `display.framerate`
  (`MKSM_FRAMERATE`: 60, 120, 240, monitor; 60 the default, paced to the game as above) has a row "Frame Rate Limit"
  in the pause menu's PC rows, the main menu's PC Settings page and the F2 overlay, applied live
  (`mksm_live::applyFramerate`). The frame panel gained a fuller layout (1% low, late frames, speed, the refreshes per
  window frame, the limit and vsync). Measured on the 144 Hz monitor with `MKSM_FRAME_INFO`, the game 60 fps and 100 %
  speed in every case: monitor, window 144 (title screen and Wu Shi Map 06 while walking with the left stick); 120,
  window 120; 240, window 212 to 227 without vsync (raylib's timer falls short of its cap), the first level's fight
  included. The game's pictures still change 60 times a second: the higher limits draw each one two to four times.
- **Widescreen 2D (2026-12-10).** The 3D view already widened with the aspect (`0x4F4E08`); the 2D screens were
  stretched. Now each keeps its 4:3 shape, x' = a x + b with a = k = (4/3) / aspect and b putting it at its anchor
  (left edge, right edge or the middle; nearly full-width backgrounds stay stretched), in five hooks
  (`installWide2d`, research in `docs/research/2026-12-10-widescreen-2d.md`):
  - the Flash clip shapes (`0x22F510`, the matrix at `0x4F45D0` squeezed per shape and restored after it): a clip
    element is anchored by its whole box (rows keep picture and text together); a clip spanning the screen without a
    full-width element is a background (stretched); a clip with one is a dialog (its edge pieces pinned to the edges,
    the rest anchored by the dialog's box, which text and boxes inside it follow). The character select's
    characters are pictures too, one clip player each (`0x5C0798 + slot * 0x348`, set up by `0x13B4C8`): kept in the
    middle together;
  - the font (`0x37E4B8`, the glyph vertices, in a 640-wide frame even while loading); the port's own text keeps its
    anchor;
  - the sprite objects (`0x265F50`, the XYZ2 words of the packet's last sprite): a full-width picture (the legal text,
    the loading screen; told from a fill by its texture S range) in the middle; the pause panel's pieces (allocated by
    `0x30F948` within the panel builder `0x192040`) by the panel's box; a narrow sprite list (`0x266B10`, `0x266FD0`)
    as a whole, at its side (the HUD) or in the middle; a list from edge to edge (two players) per side, or stretched
    to fit when a piece crosses the middle (Ko-op, whose two bars meet there: each side's outer 16 % at the 4:3 scale,
    the rest stretched to the middle);
  - the rectangles (`0x24BC60`, `0x2FA260`) by their box or the dialog they lie in;
  - the loading screen's bar (`0x22E6B8`, the immediate sprite, x about the centre, called from `0x24BA10` only).
    While loading the game's 2D frame is 512 wide (`0x2FAE40` sets `0x4F500C` to 512); the sprite hook works in
    frame pixels, the font in 640.
  `MKSM_WIDE_2D=stretch` keeps the old stretch. The overlay gained F4 (steps through the aspect ratios, saved) and F11
  with the setting `display.fullscreen` (`MKSM_FULLSCREEN`; raylib's borderless window over the monitor), with a short
  notice. Checked by the user and on screenshots at 16:9 (fullscreen 1920x1080) and the maximized window (1920x1009):
  the legal text, the title, the main menu and its Quit box, Options and its pages, the brightness frame, Kontent,
  Load Game, the character select (Single Player and Versus with every character), the loading screen, the HUD in
  one player, Ko-op and Versus, the pause panel.
- **Test aids from that work.** `patches/0081`: an override of one pad port (`setPadPortOverrideState`); a pad script
  press ending in `@2` (`45:start@2`) is made on the second port only (Ko-op's "Player 2 press START"; the keyboard and
  gamepads still drive both ports alike, section 3 of `docs/QOL.md`). A Ko-op test save: slot 2's data copied to slot 3
  with the Ko-op word `+0x88` = 1 shows as "K+L" and loads (Load Game, Player 2's Start, Yes) into Goro's Lair with
  both players. `MKSM_UNLOCK_ALL=1` unlocks every character of the character select: its setup reads each slot's
  character id (table `0x4B0A10`, 12 bytes a slot) against the unlock words at `0x5D8580` (masks `0x4D9B18`); the bits
  are set in memory just before it, never written to the card unless the game saves. `tools/save_tool.py` keeps its
  backups in `saves/backups/`: a `.bak` file beside the save made the game report "The save data may be corrupt" at
  boot.

## 2026-12-10/11 - widescreen: boss bar, the in-level Start screen (map, stats, moves), a volume row

- **Boss bar.** The boss's health bar is drawn by the same sprite list as the player's, so the list became wide when
  it appeared and the player's bar moved. The lists are now grouped by screen band (`(list & 0x3FFFFFFF) | band <<
  30`, the band from the sprite's middle against H/6 above and below the centre, H at `0x4F5010`). Checked in
  Wasteland Map 13 (Sub-Zero; the bar shows after the first hit): the boss bar at the bottom in the middle, the
  player's bar in place.
- **The Start screen** (Start in a level: the Main page with the map and Character Stats, the Moves page). Only sprite
  lists, text and no clip shapes. It is told by its lists: the map page draws through `0x669200` and `0x669110`, the
  Moves page through `0x669068` and `0x669050`, and no other screen uses them (the HUD is `0x669380`, `0x668C00`,
  `0x668C48`); `startScreenOpen()` is true for 100 ms after one of them is drawn. The user's design: the sections
  stretched to fit, the tabs at the left. So, in the game's 640-wide frame:
  - x goes through `startScreenX`: the frame's outer 43..84 and 556..598 (corners, side edges, side joints) keep their
    4:3 shape at the outer edges (scale k), the rest is stretched to meet them;
  - the tabs (the top row, bottom above GS y 1966) keep their shape from the frame's corner, and their pieces meet on
    whole pixels (at 16:9 their joints fell a quarter in and both textures faded there: a gap);
  - each piece of the frame is placed on a box (`startFrameBox`, x in 4:3 pixels, y in field lines), told by its box
    as the game draws it. The game's own pieces overlap (darker shadows) or leave gaps (a pixel at the top-left
    corner, where the light map showed as a white tick, at 4:3 too); the user's rule is a grid where every piece meets
    the next at its edge. The corners keep the game's x and sit a quarter of a field line lower (chosen by eye against
    the bars); the side edges and the bars end exactly where the corners and the side joints begin. The Moves page's
    frame is the map page's half a field line lower with its left side a pixel to the right and its bars' ends a pixel
    off: it takes the map page's boxes, and its panels move up half a line;
  - the Moves page's middle joints (299.5..338.5) and the divider between them (300.5..339.5 as the game draws it, a
    pixel to their right, a quarter line off both joints): the joints on the corners' and the middle bar's rows, the
    divider in their column from one to the other, the column a pixel to the left (`kMovesMiddleLeft`, chosen by eye),
    the bar halves ending at its edges;
  - text: a string keeps its shape at the edge it shares with another string (the stats labels share their left
    edge, the values their right edge), else by its side of the screen; a lone glyph (the Moves list's cursor) at its
    right edge; the tabs' text with the tabs. Placed where the stretched screen puts that edge.
  Checked on screenshots at 4:3 (untouched), 16:10, 16:9 and 21:9, both pages, and by the user at 16:9: the corners
  approved ("perfect"); the map page approved. **Open (2026-12-11):** the Moves page's middle joints. With every
  piece meeting at its edge, the middle bar's texture and the joint's own stub of bar differ in shading where they
  meet, and the divider bends slightly where it enters the middle joint (captures in `mksm-audio-captures/startmenu-*`, outside the repository). The diagrams of the joins were drawn to
  scale with a small script (pieces as rectangles, overlaps red) before each change, at the user's request.
- **The pause menu (Select)** at 16:9: left as it is (the user).
- **A volume row** in the native pages (`audio.volume`, 0 to 100 % in steps of 10, before Skip Movies, applied live
  with raylib's master volume): built, **not yet checked on screen**.
- The main menu shows a dark box behind "Single Player" while Continue is highlighted: likely the highlight left at
  the row's old place since the Continue row was added (not the widescreen work); not looked into yet.

## 2026-12-11 - widescreen paused; the launcher

- **The Moves page's middle joints** (approved by the user at 16:9: "much better now, leave it like this"): the middle
  column a pixel to the left (`kMovesMiddleLeft` 297.5), the divider and both joints on its boxes, the bars' ends
  meeting the joints (the left bars reach a pixel into them, the right ones none), and that column rounded to whole
  pixels as the tabs are (a seam showed between a bar and a joint at a quarter pixel).
- **Widescreen problems found, left for later (the user: "we can handle it another way").** Traces (removed) showed:
  - the Start screen breaks after going Moves, then Main: the sprite lists' **addresses rotate** each time a page
    opens (`0x669200`/`0x669110` for the map, `0x669068`/`0x669050` for Moves at first, then `0x6692A8`, `0x6691B8`,
    `0x669350`, `0x668CF0`...), so telling the screen by its lists fails. Stable marks: every sprite object is
    allocated by `0x30F948`, and its return address names the routine that built it (the Start screen frame's sites
    are in `sub_00193870`: corners `0x1946B0`, `0x194948`, `0x194FD0`, `0x195278`; joints `0x194DE8`, `0x195460`,
    `0x1944D0`, `0x194BF0`; bars `0x19593C`, `0x1963EC`; edges `0x195E9C`, `0x1968D4`), or the layout element's
    definition (0x38-byte records at `0x4BC000`..`0x4C1000`, built by `0x185608`);
  - the main menu goes wrong after a level: `g_wideFullClips` keeps every clip player that once drew a full-screen
    element, and is never cleared, so the main menu's player after a level (`0x0130D100`, flagged by a full-width
    element) has all its elements anchored as a dialog's.
  Other open notes of the play session: Raiden's message box not stretched; "Finish him/her" to be centred as one unit
  with a small gap; the "Fatality Bonus: +650 EXP" line shows a wide gap between label and value while it slides in;
  sound effects lost when going back to the main menu (not looked into).
- **The launcher** (`launcher/`, docs/QOL.md section 7; the user's choices: C++ with raylib and Dear ImGui, a banner
  with the logo and Play over tabs, and a first-run install from the player's disc image). Its own CMake project,
  built by `scripts\build.cmd` after the game (or alone with `-LauncherOnly`) into `PS2Recomp\out\build-launcher`
  with the game build's raylib/ImGui sources. Pages:
  - Graphics, Sound, Game: the rows of `settings.ini`, read and written with the game's own table and format, now
    shared (`src/settings_ini.h`; `z_settings.cpp` uses it). New settings: `game.pc_text` (`MKSM_PC_TEXT`),
    `game.continue` (`MKSM_CONTINUE`), `game.iso` (`MKSM_ISO`, set by the install), `launcher.close_on_play`
    (launcher only: a setting without a variable sets nothing in the game). A row set by its environment variable is
    shown locked.
  - Game files: an ISO 9660 reader copies the disc image into `game\` after checking SYSTEM.CNF boots
    `SLES_535.24` (another disc is refused by name), file by file through `.part` files, on a thread with a progress
    bar and Cancel; the saves in `game\mc0` are not touched. Play starts `ps2EntryRunner.exe` with the ELF, without a
    console window, its output in `logs\game.log`.
  - Saves: the nine saved games (character, room from the ELF's room table, progress, one player or Ko-op,
    experience), Delete (the game's empty pattern, CRC written again), Back up, the backups with Restore (every
    change backs the file up first, into `saves\backups`, never beside the save), Import from a PCSX2 card (`.ps2`,
    with or without ECC; a US save renamed to the PAL name), as `tools/save_tool.py` and `tools/mc_import.py` do.
  - Steam: adds the game as a non-Steam shortcut to a chosen local account's `shortcuts.vdf` (binary VDF, other
    shortcuts kept byte for byte, the old file backed up), started as `WuShiLauncher.exe --play` (starts the game and
    waits for it, so Steam sees it running), with artwork made at that moment in `config\grid` (portrait, wide,
    hero, logo) from the port's logo and lettering and, when the HD pack is in `Packs`, the game's misty temples.
    Disabled while Steam runs (it rewrites the file when it closes). Not pressed yet on this machine.
  - Updates: asks GitHub's public releases API for the newest release (no release is published yet: "No release has
    been published yet"); installing comes with the first packaged release.
  - Mods & HD: what is found in `Packs` (the HD pack, MKSMHook); the toggles wait for the game's support.
  Game pictures come from `Packs` at run time only (the user, 2026-12-11): the banner's backdrop is the HD pack's
  sky texture `4c912549c69df556-...` (a band of it under a dark gradient), a plain gradient without the pack. The
  lettering is Cinzel (OFL, `assets/fonts/` with its licence), the body text the system's Segoe UI.
  `launcher_tests` (102 checks: an ISO image, a memory card with and without ECC, save files, the settings text, the
  VDF round trip, the shortcut id against zlib's CRC-32, versions and JSON) runs with `-Tests` and `-LauncherOnly`.
  `--page <tab>` opens a tab first; `scripts\screenshot.ps1 -ProcessName WuShiLauncher` captures its window.
- **The launcher, second round** (the user's review of the first one):
  - Settings removed from the launcher and the game's menus: Skip Movies (it breaks the story at some points), the
    port's own volume (the game's sound settings take its place), PC wording and the Continue row as separate
    settings. In their place **Classic mode** (`game.classic`, `MKSM_CLASSIC=1`): the game as it was made, without the
    port's changes to its menus and text (`applyClassicMode` in `z_settings.cpp` sets the five variables listed in
    AGENTS.md where they are not set; the save deletion is not installed).
  - **The language changes only the words** (docs/research/2026-12-11-sound-options-and-language.md, B). The
    language picker `0x227378` is replaced to return English always, and the boot's text queue `0x1CFB98` (the only
    reader of the language word `0x4E5C08` for the text, through the getter `0x1E7120` after its first call) is
    wrapped with its resume entries: the word reads as the chosen set while a piece of it runs and is put back after.
    So the two text assets come from the chosen set and everything else (the splash screens, the label pictures, the
    voices, the per-language layout offsets) stays English. The PC wording and the font labels follow the text's set
    (`g_textLanguage`), not the word.
  - **Sound page**: the game's own sound settings, read from and written into the save file (music, effects and speech
    volume, floats at 0x48, 0x4C, 0x50; the output byte at 0x54: Mono, Stereo, Surround, Digital), with the CRC
    written again and a backup before the first write of a session; the game applies them at boot. A percent slider
    keeps any value (this machine's save had 0.75, not a step of 0.1).
  - **Game files**: the disc image goes in the `games` folder beside the launcher; the launcher looks for one every
    3 s while the game is not installed and offers to install it (once per image).
  - **A single exe**: started where none of its files are (the Desktop, say), it makes a folder `WuShi Recomp`, moves
    itself into it and starts again from there, making `games`, `Packs`, `saves`, `logs` and `settings.ini`. The
    logo and Cinzel are built into it (resources `LOGO`, `CINZEL`).
  - **Updates** like a store's: a release holds `WuShiLauncher.exe` (all a player downloads by hand) and
    `WuShiRecomp-files.wspak`, a package only the launcher reads (`tools/make_release.py` writes both and the release
    notes): an 80-byte header (magic `WSPAK\0\0\1`, the index size, the index's SHA-256), the index (`#version <tag>`,
    then `<sha256> <size> <method> <packed> <offset> <path>` a line) and the files, stored or LZMS compressed (the
    Windows Compression API, cabinet.dll; Python reaches it through ctypes). The launcher reads the header and the
    index with HTTP range requests (a server answering 200 is read up to the range), checks the index against the
    header's SHA-256, and downloads only the byte ranges of the files whose hash differs (into `.update`, unpacked and
    checked, then put in place; the running launcher is renamed aside and replaced). **The release checksum** (the
    index's SHA-256) names the exact set of files: it is written in `release.txt` beside the launcher after an update
    (or a check that finds every file equal), shown on the Updates page with the newest release's, and printed in the
    release notes; the same tag with other files is a new release. The first update of a new folder is the download
    of the game's program. `WUSHI_UPDATE_SERVER=<http://host:port>` replaces GitHub's API and download addresses (a
    local test server); `--update-now` checks and installs without the window. Release 2026-12-11 (v0.1.0): 30 files,
    167 MB, 41 MB packed (LZMS took 30 s); tested on a local server with range support: a folder with only the launcher
    downloaded the other 29 files (38.6 MB), all hashes equal, then "up to date"; v0.1.0 published again with one
    changed DLL: the new checksum showed, only that file came (110 KB); a server without ranges also worked.
  - **Mods**: "Install a mod..." takes a `.zip` (unpacked by Windows' `tar`: textures to `Packs\replacements`, text
    packs to `Packs\lang`, `.elf` to `Packs`), a `.txt` or an `.elf`. **The HD pack download**: the newest release of
    `joaodvalexandre/mksm-mods` (a mirror of TheSampaio's pack and ermaccer's MKSMHook, made by the user) holds
    `HDTextures.p1.zip` and `HDTextures.p2.zip`, every `HDTextures*.zip` is downloaded in turn, checked against
    GitHub's SHA-256 digest, unpacked and deleted (free space checked first, Cancel). The two zips were checked
    against `Packs/replacements`: 1443 + 1443 PNGs, none repeated within or between them, together exactly the 2886
    of the pack, every one equal in size and CRC. Not tried for real: the repository was still private.
  - **Steam**: no account list; the shortcut goes to the signed-in account (`HKCU\Software\Valve\Steam\ActiveProcess\ActiveUser`),
    else the most recent one in `loginusers.vdf` (`MostRecent`, then the newest `Timestamp`, then `AutoLogin`). It is
    named "Mortal Kombat: Shaolin Monks" (the user's choice for the Steam library) with pictures composed at run time
    from the HD pack in `Packs/replacements` (never committed): the cover is the character select's courtyard with
    Kung Lao left and Liu Kang right and the title logo, the banner and hero the main menu's scene, the logo the title
    screen's (keyed out of its black). Steam running: the button offers to close Steam, waits for it to exit
    (`steam.exe -shutdown`), writes, and opens the library again (`steam://open/games`). The pictures are rewritten
    once the HD pack is downloaded. `--steam-art <folder>` writes the four pictures for a look. Tried on this
    machine's Steam: the shortcut and its pictures showed in the library (the user, 2026-12-11).
  - **Compact pages**: the help beside each setting instead of under it, a lower banner, tighter rows; the Saves page
    has its backups (a list and Restore) and the PCSX2 import side by side.

## 2026-12-11 - v0.1.1: woven high resolution, the 2D in a 4:3 box, the first save, developer-only menus

The changes asked for after the first release (the user), published as v0.1.1 to test the launcher's update:

- **Resolution, woven** (docs/research/2026-12-11-resolution.md, `patches/0083`). The old "progressive" option
  (`PS2X_GS_PROGRESSIVE`) shook: the frontend's weave was skipped and paraLLEl-GS's field-aware scanout moved every
  phase-0 field up a row, the phase taken from CSR.FIELD, which this game's late frames do not keep (a buffer shown
  for two fields moved a row and back). Now `display.resolution` = 1 or 2 (`PS2X_GS_RESOLUTION`): at 2 the scanout
  is the field-aware 2x one (4 samples or more) with a constant phase, so no field is ever moved, and the frontend
  gets each field's own rows (its even rows, `GsFieldBlend::takeOwnRows`) and weaves them as at 1x: a 1280x448
  picture, still woven, with the weave's pairing by display buffer and its learned field order. `PS2X_GS_FIELD_PHASE`
  and `display.progressive` are gone.
- **The weave is always on**: `display.deinterlace` left the settings (launcher, pause menu, F2 menu);
  `MKSM_DEINTERLACE=0` stays as a diagnostic.
- **The 2D screens in a 4:3 box** (`MKSM_WIDE_2D=center`, the default): at a wider aspect the 3D view widens and every
  2D piece, backgrounds too, is squeezed into a 4:3 box in the middle; the anchored layout of the earlier entries is
  `MKSM_WIDE_2D=anchor` (paused work).
- **The first save**: with no save the boot asked "No MKSM save data found. Do you wish to create save data and save
  now?" (system message 69, built by `0x218220` each frame; it returns `0x3F4` once Yes is chosen and its five callers
  `0x21F37C`..`0x21FCB4` then create the save). The builder is replaced to return `0x3F4` at once (with the other
  boot boxes; Classic mode keeps the question).
- **Developer-only menus**: the runtime debug panel opens with F1 only with `PS2X_DEBUG_PANEL=1` (`patches/0082`),
  the port's F2 overlay only with `MKSM_SETTINGS_MENU=1`.
- **Launcher**: the open-folder buttons make the folder first (the save folder does not exist before the game's first
  save, and the shell opened nothing); after the HD pack download, Steam is restarted (asked first) so it reads the
  new pictures: Steam reads its grid folder when it starts, so pictures written while it ran stayed the launcher's
  stand-ins (seen on the user's library: the files were right, Steam showed the old ones); the logo's place over the
  hero is written beside the pictures (`<id>.json`: bottom left, 90 % wide, full height, the user's choice in Steam).
- `.recomp.json`: status released, the releases link, current notes (recomp.fyi reads the versions from the releases).
- **Launcher, more**: at start, when the check finds a new release (or the game's files not downloaded yet), a box
  asks Update (Download), Remind me later or Never remind me (`launcher.update_reminders`=0; the Updates page turns
  it on again). With "Close when the game starts", the launcher hides while the game runs and shows again when it
  closes (`launcher.reopen_after_game`, on by default; a Steam start `--play` opens the window after the game too, so
  Steam counts the whole session). The game's program and its DLLs live in `bin\` (the package's paths `bin/...`;
  `findRunner` looks there first; `release.txt` moved to `bin\`, read from the old place too), and a launcher
  that finds `bin\ps2EntryRunner.exe` removes the old copies of the same names beside itself (v0.1.0's layout).
  Verified: the release script's tests (bin paths), the launcher's 148 checks, `--play` with the game closed by hand:
  the launcher's window came back; the start box in a folder with no game files ("30 files to download, 39.0 MB").
- **Verified in the game** (quick build, a run with no save folder, 16:9, `PS2X_GS_RESOLUTION=2`): "[mksm] no save
  data: the game creates it" in the log, no question shown, the game's "Saving data" notice, then the title screen; a
  new `BESLES-53524` of 198,876 bytes with a valid CRC (the user's save was copied aside and restored byte for byte).
  The pictures are 1280x448; ten title screens 3 s apart are identical in the logo area. The main menu sits in the
  middle 4:3 (x 160..1115 of 1280); a strip of the menu's own screen effect stays at the top left of the margin (the
  menu never clears the margins; to be handled with the wide UI rework the user plans).

## 2026-12-11 - PS2Recomp fork

The submodule now comes from the project's fork `joaodvalexandre/PS2Recomp` (level with upstream `ran-j/PS2Recomp`
on 2026-12-11, so the pinned commit `e563698` is the same). The fork's branch `wushi` is `e563698` plus the 77 patches
of `patches/`, one commit each, in name order (`MKSM patch NNNN: topic`); its 99 changed files were compared with the
build's patched submodule and are identical. The build still applies `patches/` on the pinned commit: the branch is
for sending the patches upstream and for reusing the runtime in other recomps, refreshed after a patch changes.

## 2026-12-12 - HD textures, step 1: PCSX2 pack names (probe)

Plan: `docs/research/2026-12-11-hd-textures.md` (eight steps; this is step 1, the probe). `patches/0084` adds
`ps2xRuntime/include/runtime/gs/gs_texture_hash.h`: the name PCSX2 gives a texture in a replacement pack, from a copy
of GS memory, written from PCSX2's own code (master `cf68d51`: `HashTextureLevel`, `HashCacheKey::Create`,
`GSOffset::BNHelper`, `GSClut::Read32`, `WriteCLUT_T32_I8_CSM1`):

- texture hash: XXH3-64 (xxHash v0.8.3, fetched by CMake, header only) over the texture's 256-byte GS blocks in
  block-row order (PCSX2's block numbering: page width in pages of the format, so TBW/2 for T8 and T4), or for a texture
  smaller than one block its texels unswizzled row by row (indices one byte each, CT32 four bytes);
- palette hash: XXH3-64 over the 16 or 256 32-bit entries; CT32/CT24 palettes in CSM1 only (T8: the 16x16 picture with
  bits 3 and 4 of the index swapped, CSA moving the 16-entry groups; T4: the 8x2 picture);
- bits: PSM | TW << 6 | TH << 10; names `%llx-%llx-%08x` (palette) or `%llx-%08x`.
- Not handled yet: regions (`-rWxH`, one file of the pack), mipmap chains, CT16 palettes, CT16/CT24 textures.

Diagnostic `PS2X_HD_PROBE=<pack folder>` (GPU backend only, `[mksm-hd]`): every TEX0 the game writes (A+D, PACKED
and REGLIST descriptors) is named from a read-back of GS memory (one read-back after each upload: slow, announce
the run) and looked up in the pack's file names: `match`, `texture only` (the texture hash is in the pack but not
with this palette: a palette mistake) or `no match`; counts every 10 s.

Verified: the unit test "texture names are made as PCSX2's replacement packs name them" (texel addresses against the
runtime's swizzle helpers, the block-order hash, the palette index swap, the name format). **Not run in the game
yet**: next step, run the probe on the title screen, the character select and a level (the pad script of AGENTS.md
with `MKSM_SKIP_MOVIES=1 MKSM_BOOT_MESSAGES=1`, the save backed up first) and read the share of full matches
(pass: a few hundred in a level, none false).

## 2026-12-12 - Open: enemy sound effects missing (to research)

Reported by the owner: some sound effects of the enemies and bosses do not play, for example Sub-Zero's ice ball
(the fight is Wasteland Map 13 in the debug Map Select, `MKSM_DEBUG_MENU=1`). The player's own sounds, the music and
the menus play. Not measured yet. Candidates, from what the sound unit leaves out (`patches/0040`: no reverb, no
noise, no pitch modulation, volume sweeps applied at once) and from how the game plays them:

1. Volume sweeps: a voice whose volume register is in sweep mode (bit 15) may get a wrong level, silence included, if
   "the target applied at once" is read from the sweep's settings. Positional (3D) sounds of enemies are the likely
   users of sweeps or of negative (phase-inverted) volumes.
2. The effect (reverb) bus: a sound sent only to the wet bus (VMIXEL/VMIXER on, VMIXL/VMIXR off) is silent without
   reverb.
3. Noise or pitch modulation voices (NON, PMON): an ice or wind effect may be noise-based.
4. Voice allocation and timing: KON and KOFF of the same voice in one tick, more than 48 voices asked at once, the
   driver's priorities; or the libsd ordinals that run LIBSD.IRX's own code (`sceSdProcBatch`, `sceSdNote2Pitch`).
5. The sound bank of the enemy never loaded (a file or sector read that fails: run with `MKSM_ISO` set).

Plan on Windows: the Sub-Zero fight with `MKSM_TRACE_LIBSD=1` and `MKSM_AUDIO_WAV=<file>`, the same moment in
PCSX2 (`D:\Projects\Recomps\pcsx2-portable`) for comparison; a voice-level diagnostic (each KON: voice, start
address, raw volume registers with the sweep bits, pitch, ADSR, the dry and wet mix bits, NON/PMON) tells 1 to 4
apart. The runtime side is cloud task 28 (`docs/CLOUD_TASKS.md`).

## 2026-12-12 - cloud: the game's full title out of the patches

Cloud task 18. In the added (and the matching removed or context) lines of `patches/0015`, `0016`, `0017`, `0019`,
`0020`, `0021`, `0023`, `0024`, `0025`, `0027`, `0067`, `0071` and `0083` the game's full title and its short form
were replaced by "MKSM" (comments, the window title test of `0023`, the Discord text and its tests of `0067`). Lines
that `0019` removes from `0017`'s text and `0083` carries as context were changed together, so the chain still
applies. Verified: all 83 patches apply in order on the pinned tree (`git apply --ignore-whitespace`) and a
case-insensitive grep of the title over the patched submodule finds only upstream's `games_database.cpp`; the Linux
test suites were run (see `docs/cloud-notes.md`). The PS2Recomp fork branch `wushi` still holds the old comments until it is refreshed from `patches/`.
## 2026-12-12 - Cloud: the text pack checker knows the port's strings (task 20)

`tools/text_pack.py` knew two `[port]` keys; `kPortStrings` has 32. It now reads the keys from `kPortStrings` in
`src/mksm_overrides.cpp` when the source is beside it and falls back to `PORT_STRINGS` (key and English text) kept in
the tool. Verified: `python -m unittest discover -s tools/tests` (51 tests, all pass), including a test that the
fallback list equals the source's table in content and order, that the new keys raise no warning and that an unknown
key still does. `docs/TRANSLATING.md` lists the keys with their English text and says the menu labels are words a pack
translates. Nothing to check in the game; the C++ is unchanged.
## 2026-12-12 (cloud): settings file tests

Branch `cloud/2026-12-12-settings-tests`. `tools/tests/settings_ini_test.cpp` tests `src/settings_ini.h` (parser,
writer, table) with plain g++: 105 checks pass on Linux. No source change. `docs/research/2026-12-12-settings-review.md`
lists the behavior pinned down and four findings (two writers overwrite each other, a UTF-16 file is read silently
as empty, the environment is applied once at start, no fsync before the rename). `z_settings.cpp`'s `save()` was
read, not run (Windows APIs). Nothing here needs the game.
## 2026-12-12 - cloud: review of the front-end menu code (task 22)

Read-only review of `src/mksm_overrides.cpp` (`kShapeDraw` to `installFontLabels`), written up in
`docs/research/2026-12-12-frontend-menu-review.md`. No source changed, nothing built or run. From the code: the
nested guest calls are correct (context saved, the redraw's `pendingReturn` order is right); `GuestHook::pendingReturn`
is a single slot, so a hooked function entered again from inside itself loses the outer `After` (inferred whether the
screen render nests); a label queues 9 font strings and takes 9 ring slots (the main menu about 81 of the font
queue's 127, a screen under 170 of the ring's 256 slots); Options flags are not reset when the screen is left from the
top page by an unusual path. Candidates for the open flicker, all unconfirmed: a lost `After` of the screen render, and
the font queue filling. Needs Windows: two diagnostics described in the note.
## 2026-12-12 - Cloud: the patches against upstream `main` (task 26, research only)

Note: `docs/research/2026-12-12-patches-upstream.md`. Measured (commands on Linux, no game): the pin `e563698` is an
ancestor of upstream `main` (`a25c97a`), 25 commits ahead; 24 are small, one (`ccc1655`, #359) is 90 files and
+14473 lines and also does what our 0004, 0007, 0008, 0009, 0011, 0013-0015, 0021, 0025, 0030, 0045, 0072 do, and adds
its own SPU2 and IPU. A merge of the whole patch stack with `main` conflicts in 32 files. Inferred, not built: which
patches are superseded, and an offer order (small fixes first, the GS backend and SPU2 last). Nothing was run on
Windows and no code changed.
## 2026-12-12 (cloud) - save manager design, copy of a saved game

- Task 27: `docs/research/2026-12-12-save-manager.md` (the save's parts as the loader copies them: header 0x04-0x43,
  options 0x44-0x6A3, world data 0x6A4-0x1327, nine slots, 4 trailing bytes; what the page shows; what each write
  must keep safe). Where the unlocks live is **not known**: inferred to be the world data or the header table; a
  Windows probe is `save_tool.py diff a.sav b.sav` around one unlock.
- Added `saves::copySlot` (launcher) and `save_tool.py` `copy-slot`, `parts`, `diff`. Verified on Linux with synthetic
  files only: `launcher_tests.cpp` built with g++ from `launcher/src/*.cpp` without the Windows files (154 checks, 0
  failed), `python3 -I -m unittest discover -s tools/tests` (53 tests, 1 skipped). Not tried on a real save or in
  the game; the launcher window code is unchanged.
## 2026-12-12 - Cloud: enemy sound effects, the sound unit's side (task 28)

Branch `cloud/2026-12-12-enemy-sfx`, `patches/0085`, research in `docs/research/2026-12-12-enemy-sfx.md`. Read from the
code and tested on Linux with synthetic voices; nothing was heard or run in the game.

- Found in the code: the libsd ordinals without a native form (`sceSdProcBatch`, `sceSdProcBatchEx`, ...) run LIBSD.IRX's
  own code, which writes SPU2 registers that no native sound core reads: whatever a driver sets through them is lost.
  Volume sweeps were applied at once (a decreasing sweep = silent from the first frame). Effect-bus-only voices are
  silent (no reverb). NON and PMON are stored, never applied.
- Changed: voice volume sweeps now slide (psx-spx rules; `PS2X_SPU2_SWEEP=0` keeps the old behaviour); `VOLXL/VOLXR` read
  the level. New diagnostics, off by default: `MKSM_TRACE_SPU2_VOICES=1` (`[mksm-spu2]`: each KON with its registers and
  mix bits, each voice that ends unheard, the count of SPU2 register writes made by IOP code) and
  `PS2X_SPU2_WET_AS_DRY=1` (effect-bus-only voices mixed dry).
- Verified: `ps2_iop_spu2_tests` 13/13 (3 new), IOP emulator and import suites, `ps2x_tests` 545/545 on Linux.
- Not verified (needs Windows): that any of this is the cause of the missing sounds. What to run: see the research note.
## 2026-12-12 - Cloud: patch 0084 (texture names) built and reviewed on Linux

Task 23, from `hd-textures`. `scripts/linux-tests.sh` applies all patches and builds with xxHash v0.8.3 fetched by
CMake (the cloud reaches GitHub; no script change needed). Patch 0084 compiled without a change; `ps2x_tests`
547 passed, 0 failed with the added test "texture hashes: CT32 and T4 blocks, small textures, palettes with CSA"
(CT32/T4 block hashes, small textures unswizzled with the padding skipped, T8 palette with CSA, CT24 palette, T4
palette, name bits); the IOP suites pass. The patch was regenerated against the tree with 0001-0083 applied.
Review of `gs_texture_hash.h` against PCSX2's source: block order, TBW of T8/T4, the small-texture path, the T8
palette swap and CSA, the name format all agree (read in the source); differences (regions, mipmaps, other formats,
the palette read at hash time instead of at the CLUT load, CSM2/CT16 palettes) are listed in
`docs/research/2026-12-12-texture-names-review.md`. Not verified: that the names match the owner's pack (needs the
game, `PS2X_HD_PROBE`).

## 2026-12-12 (cloud, task 24): the rest of PCSX2's texture names

Branch `cloud/2026-12-12-texture-names-2` (on top of task 23's branch). `gs_texture_hash.h` (patch 0084) now also
handles CT24, CT16 and CT16S textures (expanded RGBA with TEXA, TEXA bits in the name), clamp regions (`Region::fromClamp`,
`-rWxH` names, the block or texel branch of `HashTextureLevel`), mipmap chains (`mipLevelTex0`, `textureHashMips`, `-mipN`
names) and palettes for CT16/CT16S (CSM1 and CSM2) and CT32/CT24 CSM2 (`paletteFull`). Verified: all tests pass on Linux
(`ps2x_tests` 548 of 548, the IOP suites), the new test builds its expected values from the swizzle helpers and from
PCSX2's formulas written out (the CLUT shuffle of `WriteCLUT_T16_I8_CSM1` is emulated in the test). Inferred, not run:
that the names equal PCSX2's on real data. Which PCSX2 setting matters (hardware mipmapping) is in the research note.
## 2026-12-12 - cloud: the texture pack index (task 25, `patches/0086`, `tools/hd_pack.py`)

Branch `cloud/2026-12-12-pack-index`, from `hd-textures`. Step 3 of the HD texture plan: reading a PCSX2-format pack's
file names into a map, without touching any pixel.

- `ps2xRuntime/include/runtime/gs/gs_texture_pack_index.h` (standard C++ only): `parseReplacementName` (all six name
  shapes of `ParseReplacementName`, `.png` and `.dds` in any case, hex in either case, paths with `/` or `\`),
  `PackIndex` (map from `Key{texHash, clutHash, bits, regionW, regionH}` to the file; counts the files seen, the
  ignored (not png/dds), the unparsed (kept as a list of the first 200 names) and the duplicates (the first file wins)),
  `scanFolder` (recursive) and `scanZip` (reads only the end record and the central directory by seeks, zip64 and a
  comment after the end record handled; nothing is extracted or inflated).
- `tools/hd_pack.py stats <folder or zip>` (standard library only): counts per PSM, palette or not, regions, dds,
  duplicates, names that do not parse; same parse rules as the C++.
- Verified by tests: `ps2x_tests` 547 passed, 0 failed on Linux (the new case "a texture pack is indexed by the names
  PCSX2 gives its replacement files": every shape, 15 names that must not parse, folder scan on a temporary tree,
  synthetic zips with stored and deflated entries, a directory entry, a comment, zip64, damaged zips); the three IOP
  suites pass; `tools/tests/test_hd_pack.py` (8 tests). The test zips are written by the test itself.
- Inferred, not verified: the OLD region encoding (`r<hex64>`) is kept raw and also split as low 32 bits = width, high
  32 bits = height; PCSX2's real split was not checked (no access to its source in this run). The owner's pack has no
  such name (its one region file uses `r641x201`), so nothing depends on it yet. Duplicate names: PCSX2's choice
  between two files for one key was not checked (the index keeps the first).
- Needs Windows: nothing in the game uses the index yet; run `python tools/hd_pack.py stats Packs\replacements` (a folder
  or the pack's zip) and compare with the research note's measurements (section 2: 1592 T8 + palette, 1293 T4 + palette
  with 1 region, 1 CT32; no name should be listed as not parsing).
