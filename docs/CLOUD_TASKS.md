# Cloud tasks

Work queue for the cloud scheduled task "MKSM cloud developer" (started by hand by the owner). The cloud agent has
the repository but no game files, no Windows and no GPU: it cannot generate the game's code or run the game, only
build and run PS2Recomp's tests on Linux. Its work is merged into `vu1-native` on Windows after a build and a run of
the game. The rules in `AGENTS.md` apply; this file adds the cloud-specific ones.

## Rules for a cloud run

- Start from the latest `origin/vu1-native`; create a new branch `cloud/<YYYY-MM-DD>-<short-topic>` (add `-2`, `-3`
  if the name exists) and do all the work there (a task may name another base branch, such as `hd-textures`: then
  start from that one). Never commit to or merge into `vu1-native`, `hd-textures`, `master`, `pal-restart`, `sound`
  or `archive/*`, and never push to the PS2Recomp fork (`joaodvalexandre/PS2Recomp`): its branch `wushi` is made on
  Windows from `patches/`. Push only the new branch.
- One task per run: the first task below that is not done and not blocked (or a task an earlier run left half done,
  per `docs/cloud-notes.md` on the latest `cloud/*` branch).
- A change to PS2Recomp is a patch in `patches/` (next free number, `NNNN-topic.patch`), as small as possible,
  marked `// MKSM:`, with a regression test in `ps2xTest` or `ps2xIOP/tests`. Build it the way below and run every
  test: all must pass before the commit. Write the patch as `git -C PS2Recomp diff` of only the files you changed,
  relative to the tree with all earlier patches applied; the Windows build applies patches with
  `git apply --ignore-whitespace` and the PS2Recomp sources use CRLF line endings: keep them.
- What cannot be verified without the game stays off by default behind an `MKSM_*` (or `PS2X_*`) toggle, documented.
- English only. Never add game files, generated code, captures, or GitHub Actions workflows (the owner removed CI
  on purpose: cost).
- At the end: tick the task here (`[x]`, or `[!]` with the reason when blocked), add what was tried and measured to
  `docs/MKSM.md` (a short section dated that day, "cloud" in its title), update `docs/cloud-notes.md` (what is done,
  what is left, how to verify it on Windows: the command and the output to look for), commit, push the branch, and
  send a push notification starting with "MKSM:" naming the branch and the result.
- Budget: about 45 minutes. Stop at a working, tested state, even if the task is not finished.

## Building the tests on Linux

Established by task 1 (run on 2026-12-05, Ubuntu 24.04, g++ 13, 2 cores): **`scripts/linux-tests.sh [workdir]`** does
all of it. No `apt` is needed (the cloud has no package mirror); what it does and why:

1. Submodule at `$PS2RecompCommit`, `clean -fdq -e out`, all patches with `git apply --ignore-whitespace` (all apply).
2. raylib 5.5 is fetched by the runtime's CMake and wants X11 development headers (RandR, Xinerama). The script clones
   raylib itself, turns its "cannot disable both Wayland and X11" error into a message, and passes
   `-DFETCHCONTENT_SOURCE_DIR_RAYLIB`, `-DGLFW_BUILD_X11=OFF -DGLFW_BUILD_WAYLAND=OFF`: GLFW builds its null platform
   (the tests open no window). Also `-DOPENGL_INCLUDE_DIR=<empty dir>` and an empty `libGL.so` on the link line.
3. The runtime needs libavcodec, libavformat, libavutil, libswresample, libswscale through pkg-config. Without a system
   package the script builds FFmpeg n7.1 static and minimal (`--disable-programs --disable-autodetect --disable-x86asm`),
   about 4 minutes on 2 cores, once.
4. `-DCMAKE_CXX_FLAGS=-msse4.1` (and C): upstream uses `_mm_extract_epi64`, `_mm_max_epi32`, `_mm_blendv_ps`; MSVC
   needs no flag, GCC does.
5. Configure with `-DPS2X_GS_BACKEND=CPU -DPS2X_IOP_BUILD_TESTS=ON -DPS2X_BUILD_STUDIO=OFF -DPS2X_ENABLE_LTO=OFF`, build
   `ps2x_tests ps2_iop_emulator_tests ps2_iop_import_tests ps2_iop_spu2_tests`: configure 45 s, build about 2.5 minutes
   (254 objects, Release). Rebuilding after a patch change is incremental.
6. Run the three IOP suites from anywhere (under a second each) and `ps2x_tests` **from the `PS2Recomp` directory**
   (the test "VU0 macro mappings cover all S1/S2 enums" reads `instructions.h` by a relative path, and fails elsewhere).
   `ps2_iop_compatibility_tests` exists in `ps2xIOP/CMakeLists.txt` but is not built by the script (not in the
   Windows build either).

Result on Linux: the three IOP suites pass (emulator, import, 9/9 SPU2); `ps2x_tests` 503 of 504 pass. The one failure
is **Linux only**: "VU FTOI saturates and CLIP compares with the magnitude of w" (`ps2_float_semantics_tests.cpp`).
GCC constant-folds `_mm_cvttps_epi32` on the test's constant inputs and saturates to `0x7FFFFFFF` where the CPU gives
`0x80000000`, so the XOR in `ps2_vu_ftoi` yields the wrong value; with non-constant inputs (checked with a `volatile`
operand) the result is right. A test-only artifact; not fixed here (a test written with `volatile` inputs would do).

## Tasks

Each task: research first, write what was found in `docs/research/<YYYY-MM-DD>-<topic>.md` (what is certain from the
code or a test, what is inferred), then fix only when the fix is clear and a test can show it. A task that ends with
a finding and no fix is a good result.

1. [x] **Linux test build.** Make the recipe above work, write the exact commands in "Building the tests on Linux"
   (packages to install, configure and build lines, how long it takes), and note any test that fails on Linux but
   not on Windows (do not fix those in this task; list them).
2. [x] **Thread-safety review of the IOP thread (`patches/0062`, new on 2026-12-07).** The IOP now runs on a thread
   of its own (`PS2Runtime::iopThreadLoop` in `ps2xRuntime/src/lib/ps2_runtime.cpp`, after the patches are
   applied). Done 2026-12-07 (cloud): `docs/research/2026-12-07-iop-thread-audit.md`, one race fixed by `patches/0063`. Every EE call into the IOP takes `m_iopMutex`; the IOP's SIF commands are queued for the game thread
   (`queueIopSifCommand` / `drainIopSifCommands`). Audit, with the patched tree: every `IopHost` callback the IOP can
   make from its thread (`ps2xIOP/include/ps2x/iop/iop_host.h`, implemented in `ps2xRuntime/src/lib/ps2_iop_host.cpp`:
   guest memory, host files, memory cards, `allocateIopHandle`, `m_activeRdram`, logging) and every runtime path
   that reaches `m_iopSubsystem` without the lock; the SPU2 output ring's single-writer assumption
   (`ps2_spu2_output.h`); shutdown order (`~PS2Runtime`, `stopIopThread`); `resetIop` while the thread runs. List
   each race found with the two threads and the shared state. Fix the clear ones as a new patch with a test (a test
   that runs the threaded IOP beside EE calls, under a sanitizer if the Linux build allows `-fsanitize=thread`).
3. [x] **Jumps into the heap at area changes.** (done 2026-12-07, branch `cloud/2026-12-07-heap-jumps`: research note
   `docs/research/2026-12-07-heap-jumps.md`, diagnostic `PS2X_TRACE_GUEST_WRITES`, patch 0064; no fix, see the note.) Three times the game jumped to an address with no generated code
   while changing area, and hung: `0x4159AC -> 0xF5F080`, `0x3512B0 -> 0x7F7F00FF` (loading Tombs Map 1), and a list
   walker at `0x340E88`/`0x340ED0` calling a function pointer 0xC below its argument (to `0x15E9C14`). Intermittent,
   not repeated on demand (`docs/MKSM.md`, sections of 2026-12-07). Without the ELF you cannot disassemble the game,
   so research the runtime side: how PS2Recomp dispatches an indirect jump or call to an address without a function
   (`dispatchGuestBranch`, the `missing-target` path), whether a race could make the game read a stale function
   pointer (the VIF1 worker of `patches/0059` and the IOP thread of `0062` both write guest memory while the game
   thread runs: SIF DMA from the IOP, `isceSifSendCmd` packets in the guest heap via `guestMalloc`), and whether
   `guestMalloc` / `guestFree` (EE heap used by the runtime itself) can hand out memory the game also uses. Write
   the candidates ranked by likelihood, with what a Windows run should log to tell them apart (a diagnostic behind
   `MKSM_TRACE_*`, off by default, may be added).
4. [x] **A faster IOP interpreter** (cloud run 2026-12-07, `patches/0065`: benchmark added, one cheap fix, 86.5 -> 92.2 M instructions/s; see `docs/MKSM.md`). Less urgent since the IOP has its own thread, but it still bounds how much IOP
   time fits in each millisecond (`ps2xIOP/src/emulator/iop_emulator.cpp`: `runCycles`, `runCpu`, `step`;
   `core/iop_cpu.cpp`: `executeInstruction`; `core/iop_memory.cpp`: `read32`; `imports/iop_imports.cpp`: `decode`,
   called for every instruction; `core/iop_kernel.cpp`: `beginNextReady`). Write a micro-benchmark (a test-sized
   synthetic IRX that loops, run for a fixed number of cycles, instructions per second printed), then make the hot
   path cheaper without changing behaviour. One patch with the numbers before and after in its commit message;
   every existing test must pass.
5. [x] **What calls `_NLG_Return2`.** (done 2026-12-07: `docs/research/2026-12-07-nlg-return2.md`, `patches/0066`; needs a Windows measurement) On Windows the host profiler attributed 12 % of the game thread to
   `_NLG_Return2` (MSVC's helper for non-local gotos: C++ exception unwinding and `longjmp`), plus 2 % in
   `_intrinsic_setjmpex` (measured on 2026-12-05, before patches 0055-0062). Find in the runtime (`ps2xRuntime`:
   `PS2Runtime::dispatchGuestBranch`, the EE scheduler and its thread switches (`EeDispatcherTransfer`), the
   recompiler's generated code patterns in `ps2xRecomp`) where `setjmp`/`longjmp` or exceptions run on a hot path,
   and how often per frame. Document; if a fix is clear and testable, a patch behind a toggle.
6. [x] **Discord Rich Presence, first step** (cloud run 2026-12-07: `patches/0067`, `src/z_discord_presence.cpp`) (`docs/QOL.md`, section 6). A small host-side client for Discord's
   local IPC (Windows named pipe `\\.\pipe\discord-ipc-0` to `-9`; framing: little-endian opcode and length, then
   JSON; handshake opcode 0 with `{"v":1,"client_id":...}`, then `SET_ACTIVITY` frames), on a thread of its own,
   never blocking the game, silent when Discord is not running. First step only: "Playing MKSM", the time played. Off unless `MKSM_DISCORD_APP_ID=<id>` is set (the owner will create the Discord
   application and give the id). Put it in `src/` (a new file that sorts after `sub_*`, see `AGENTS.md`) or as a
   runtime patch, whichever fits the rules better; unit-test the framing and the JSON (no Discord needed). The
   area/room in the presence comes later (the room manager `0x5E32C0`, room table `0x4E1260`, see `MKSM_TRACE_ROOM`).
7. [x] **VU0 microprograms in `tools/vu1gen`.** Done on Windows (2026-12-06/07): `src/vu0_runtime.cpp`,
   `patches/0054`, images in `config/vu0_images.txt`.
8. [x] **Small cleanups.** (2026-12-07, cloud: the Linux-only FTOI test failure fixed by `patches/0068`; the other
   leftovers need the game, see `docs/MKSM.md`.)

Added on 2026-12-08 (the owner's order of work: in-game cutscenes, FMV movies, crackle-free sound, every map
smooth, and only then the quality-of-life features; do not start QoL work before these are done):

9. [x] **Review patch 0071 (runtime guest area).** (done 2026-12-08, cloud, branch `cloud/2026-12-08-guest-area-review`: all tests pass, one real conflict found and fixed, see `docs/cloud-notes.md`.) New on 2026-12-08, written on Windows but not built or run yet.
   It makes the runtime's guest pools (`g_runtimeGuestPoolBase`, RPC packets and servers, TLS, boot mode) and the
   invocation stacks movable (`PS2Runtime::setRuntimeGuestArea`), records the main stack in SetupThread and ends a
   "rest of RAM" heap there (`defaultGameHeapEnd`); `src/mksm_overrides.cpp` moves the area to 0x10000-0xA0000 so
   the game's heap reaches 0x1FF0000 as on the console (why: `docs/MKSM.md`, "2026-12-08 (evening)"). Build it on
   Linux and run every test first. Then look for anything else in the runtime that assumes the area at 0x1F00000 or
   the heap end at 0x1F00000 (guest pointer checks, the debug panel, the IOP host, GS/VIF code, tests), for state
   that a second `PS2Runtime` in the same process would inherit from the global pool base (the tests), and for the
   thread-safety of `m_runtimeGuestAreaMoved`. Fix what is clear, with a test; list the rest.
10. [x] **Sound crackle: how other native ports drive the sound.** (done 2026-12-08, cloud, branch `cloud/2026-12-08-sound-crackle`: research only, `docs/research/2026-12-08-sound-crackle.md`; no patch.) The owner hears crackle whenever the game drops
   below 60 fps, and in the menu music from the start, although the output reports no gap or starvation
   (`MKSM_TRACE_AUDIO`). The sound path: the IOP's SPU2 (patches 0040-0045) on the IOP thread (0062) feeding a 48 kHz
   ring (`ps2_spu2_output.h`) drained by raylib's audio stream. Research: (a) other native PS2 recompilation or
   reimplementation projects on GitHub (forks of PS2Recomp and others) and how they time and buffer the SPU2 or the
   game's sound; (b) PCSX2's approach (its SPU2 output, the TimeStretch/SoundTouch stage that absorbs speed changes);
   (c) what in this path can produce crackle without an underrun (resampling, the ring's fill level swinging, IOP
   catch-up bursts at the host clock, the menu's ADX music stream fed late by the EE). Write
   `docs/research/<date>-sound-crackle.md` with the candidates ranked and what a Windows run should log to tell them
   apart. If a fix is clear, an opt-in patch (for example `PS2X_AUDIO_STRETCH=1`, time-stretching in the output ring)
   with a test that feeds the ring at a varying rate and checks for discontinuities.
11. [x] **FMV movies (CRI Sofdec).** (research done 2026-12-08, `docs/research/2026-12-08-fmv.md`; no code) The movies are skipped (`MKSM_SKIP_MOVIES`, `src/mksm_overrides.cpp`); played,
   the player never gets a decodable picture and the game stalls at the boot movie. The game's player is CRI Sofdec
   (`c:/Projects/Ps2/Cri/movie.cpp` in the game), which decodes MPEG-2 through the IPU. Research the runtime's IPU and
   MPEG support (`ps2xRuntime`: the IPU registers and IPU DMA channels, `Kernel/Stubs/MPEG.cpp`, `sceCdStRead`) and
   what a Sofdec player needs from them (IPU commands BDEC/IDEC/CSC, FIFO and DMA behaviour, the movie's audio as ADX
   through the IOP). Write `docs/research/<date>-fmv.md`: what is implemented, what is missing, a plan. Fix only what
   a test can show (IPU command tests with synthetic bitstreams); the owner will check the movies on Windows.

Added on 2026-12-09. State: in-game cutscenes and the FMV movies play; the menu crackle is gone by ear (patch 0074,
gaussian interpolation); the owner asked for the first QoL features, done on Windows: the game's PS2 hardware text is
reworded for the PC and Square deletes a saved game on the Load Game screen (`src/mksm_overrides.cpp`, see the
2026-12-09 sections of `docs/MKSM.md`). Next on Windows: the room re-pass, then smoothness.

12. [x] **A save tool (cloud run 2026-12-09, `tools/save_tool.py`, 12 tests) (`tools/save_tool.py`).** The save file `BESLES-53524` (in `game/mc0/BESLES-53524/`, the
   owner's; none in the repository) is 198,876 bytes: a CRC-32 at offset 0 over bytes 4 to the end (reflected
   polynomial 0xEDB88320, initial value 0, NO final xor, i.e. `~zlib.crc32(data, 0xFFFFFFFF) & 0xFFFFFFFF`), 0x40
   bytes of header, the options (0x664 bytes), 0xC84 bytes, then 9 saved games of 0x5430 bytes from offset 0x1328.
   In a saved game, word +0x84 is 1 when used; an empty one is all zeros with 0xFFFFFFFF at +0xD8. Write a Python 3
   tool (standard library only) with `info` (CRC check, the used slots and what can be read of them: compare with the
   Load Game screen columns Player/Level/Progress/Time; the progress percent is the word at +0xDC... verify against
   the layout notes, say what is inferred), `verify`, `fix-crc`, `delete <n>` (same clearing as the game) and
   `backup`; it never writes without a backup next to the file. Tests in `tools/tests/` on synthetic files built by
   the test itself (never a real save in the repository). Document it in `AGENTS.md`'s layout table.
13. [x] **(cloud run 2026-12-09, `patches/0075`, branch `cloud/2026-12-09-resume-wrap`) Wrapping a recompiled function together with its resume entries, upstream.** `src/mksm_overrides.cpp` has
   `GuestHook` / `installGuestHook` / `hookedCall`: a recompiled function that is suspended at a call (a scheduler
   checkpoint returns from it with `ctx->pc` at the callee) is resumed later through the table entry of the
   instruction after the call, which still points at the original generated function, so a wrapper installed with
   `replaceFunction(address, ...)` alone is skipped after a resume and its "after" code runs too early (found by the
   2026-12-09 review). Study `PS2Runtime::replaceFunction`, `lookupFunction`, the function table and how resume
   entries are registered (`register_functions.cpp` in the generated runner, the recompiler in `ps2xRecomp`), and
   propose a runtime API (for example `replaceFunctionWithResumes(start, end, wrapper)` or a per-function "owner"
   lookup) as a small patch with a test in `ps2xTest` that suspends a wrapped function and checks that the resume
   goes through the wrapper. If the patch lands, note how the override module would switch to it (do not change
   `src/` in this task: it cannot be built without the game).
14. [x] **(research done 2026-12-09, cloud, `docs/research/2026-12-09-second-monitor-sound.md`; no fix, needs Windows runs) No sound with the window on the second monitor (research).** In four runs of 2026-12-09 night with
   `MKSM_VOLUME=10 MKSM_MONITOR=2` the mixed sound went silent after the Midway logo and the SPU2 hold counter read
   469 every 5 s instead of 938 (`MKSM_TRACE_AUDIO=1`, the `spu2:` line); the owner heard nothing even when the mix
   had music. On the primary monitor (no `MKSM_MONITOR`) every run since played with sound and 935-940 holds. Read
   how `MKSM_MONITOR` places the window (`startWindowPlacement` / `placeWindowLoop` in `src/mksm_overrides.cpp`),
   how `MKSM_VOLUME` sets raylib's master volume (`startVolume`), how the frame pacing and vsync relate to the
   monitor's refresh rate (raylib, the runtime's present path, `patches/0003`, `0047`), and how the SPU2 holds are
   paced (`servicePaced`, `kHoldCycles` in `ps2xIOP/src/emulator/core/iop_libsd.cpp`, the IOP thread of `0062`).
   Write `docs/research/2026-12-09-second-monitor-sound.md` with the candidates ranked (a 30 Hz or 120 Hz monitor
   halving or doubling something, a volume of 10 applied twice, the window placement thread racing raylib's audio
   init...) and what a Windows run should log to tell them apart. A fix only if a test can show it.

Added on 2026-12-09 (late). State: text packs (translations) work on Windows: `MKSM_LANGUAGE=<code>` reads
`Packs/lang/<code>.txt`, `MKSM_TEXT_EXPORT` writes the template; format and rules in `docs/TRANSLATING.md`, the code
in `src/mksm_overrides.cpp` (`loadTextPack`, `decodePackValue`, `encodePackValue`, `rebuildTextAsset`). The owner's
list of features for later is `docs/QOL.md` (a pt-PT translation, any release US/EU/JPN). No pack and no game text
is in the repository; never add any.

15. [x] **A text pack checker (`tools/text_pack.py`).** Python 3, standard library only. `check <pack> [--base
   <exported template>]`: parse a pack exactly as `loadTextPack` / `decodePackValue` do (sections `[system]`,
   `[text]`, `[port]`, header `language` / `base`, escapes `\n \t \s \\ \xHH`, UTF-8 to Latin-1 with the same
   typographic replacements); report lines without `=`, unknown sections, bad numbers, ids past the base's count,
   characters that become `?`, characters the game's font lacks (ã õ Ã Õ « » º ª, `docs/MKSM.md` "Text packs"), and,
   with `--base`, strings whose `%d` / `%s` sequence differs from the base's and strings much longer than the base's
   (a warning). `diff <old template> <new template>`: the ids whose text changed (for updating a translation).
   Tests in `tools/tests/` on small synthetic packs written by the test (never game text). Document it in
   `AGENTS.md`'s layout table and in `docs/TRANSLATING.md` ("Checking").
16. [x] **Text pack code review and tests.** Review the text pack code in `src/mksm_overrides.cpp` (the functions
   above, `editTextStrings`, `textLoaded`, `wrappedTextLoader`, `installGameText`, `pickLanguage`) for parsing bugs
   (UTF-8 truncated at the end of a line, `\x` at the end, a BOM, CRLF files, empty values, a `[port]` key that is
   not known), guest-memory bounds and the order of the export. If the parsing functions can move into a header
   (`src/text_pack.h`, no Windows or runtime dependencies; a header is not compiled on its own, so the unity
   batches do not shift) with a standalone test that builds on Linux (`tools/tests/`, plain C++17 and CMake or a
   one-line compiler call), do it, keeping the behavior byte for byte; otherwise write the findings to
   `docs/research/2026-12-10-text-pack-review.md`. Mark anything that needs a Windows run.
   (done 2026-12-09, cloud, branch `cloud/2026-12-09-text-pack-review`: `src/text_pack.h`, `tools/tests/text_pack_test.cpp`, `docs/research/2026-12-09-text-pack-review.md`.)
17. [x] **What is PAL-specific (done 2026-12-09, cloud, branch `cloud/2026-12-09-release-support`: `docs/research/2026-12-10-release-support.md`, research only) in the port (research for "any release").** The owner wants the US (`SLUS-21087`),
   PAL (`SLES-53524`) and, if it exists, Japanese releases to work (`docs/QOL.md` section 6). List everything tied to
   the PAL ELF: in `src/mksm_overrides.cpp` every address and expected word (group them by feature: movies, text,
   save deletion, sbrk, threads, aspect, NTSC mode, debug menu, room trace...), `src/vu0_runtime.cpp` /
   `vu1_runtime.cpp` and `config/vu1_images.txt` / `vu0_images.txt`, `config/recomp.toml`, the save name, the
   scripts. Propose a design: a per-release address table (a struct of addresses per release, picked at start by
   the ELF name or a hash), how `scripts/build.ps1` would pick the configuration, and what the US release needs that
   the notes already know (MKSMHook's US addresses, the PAL code 0x2D0 higher in places: `docs/MKSM.md`). From
   public sources, list every PS2 release of the game (regions, reprints such as Greatest Hits or Platinum, demo
   discs) with its serial and, where known, whether it is the same build as another; check whether a Japanese
   release exists; say how sure each entry is (`docs/QOL.md` section 6, "every PS2 version"). Write
   `docs/research/2026-12-10-release-support.md`. No code change in `src/` (it cannot be tested without the game).

Added on 2026-12-10. State: tasks 12 to 17 and the rename are merged and checked on Windows (`docs/MKSM.md`,
2026-12-10). The project is Wu Shi Recomp; the game is called MKSM everywhere (never its full title, no company
names).

18. [x] **(done 2026-12-12, cloud, branch `cloud/2026-12-12-title-out-of-patches`) The game's full title out of the patches.** Some `patches/*.patch` still spell the game's full title in
   comments and in test strings (`0015`, `0016`, `0017`, `0019`, `0020`, `0021`, `0023` (the window title test),
   `0024`, `0025`, `0027`, `0067` (the Discord text and its tests), `0071`, `0083`); a case-insensitive `git grep` of the
   title's words over `patches/` lists them. Replace it with "MKSM" (or "the game") in the added lines only, so that each patch still
   applies on the pinned tree and on the patches before it; for `0067` keep the runtime text the override module
   sets (`src/z_discord_presence.cpp` already says "Playing MKSM"). Regenerate each changed patch the way AGENTS.md
   says (apply the earlier ones, edit, `git diff`), keep CRLF where the sources have it, and run all the Linux tests.
   Leave the research log's history (`docs/MKSM.md`) and the disc image's file name as they are.


Added on 2026-12-10 (evening). State: the PC Settings row and page in the main menu's Options and the menu labels in
the font are on `vu1-native` (`docs/MKSM.md`, "2026-12-10 - PC settings inside the game's menus"). On Windows, next:
the PC Settings labels flicker (needs the game: not a cloud task), then the music crackle.

19. [x] **(done on Windows 2026-12-11: `tools/make_icon.py`, `assets/icon.ico`, `scripts/app-icon.cmake` (a CMake hook, no patch); the exe, the window and the taskbar checked) The game's icon (the owner's request).** The window, the taskbar and the executable should show the colour
   logo (`assets/logo-1024.png`, the shrine; not the black or white ones, see `assets/LOGO.md`). (a) A tool
   `tools/make_icon.py` that writes `assets/icon.ico` with 16, 24, 32, 48, 64, 128 and 256 px images from the PNG
   (Pillow if it can be imported; an ICO may hold PNG-compressed images, so a 256 px PNG entry plus BMP or PNG entries
   for the small sizes is fine), with a test in `tools/tests/`. If Pillow is missing in the cloud, write the tool and
   its test (skipped without Pillow) and leave `assets/icon.ico` for Windows. (b) A patch (next free number,
   `NNNN-app-icon.patch`): when `WIN32` and a CMake cache path `PS2X_APP_ICON` is set, generate a `.rc` with
   `GLFW_ICON ICON "<path>"` and add it to the runner's sources (GLFW's Windows window class loads the resource named
   `GLFW_ICON`, so one resource gives the executable, the window and the taskbar the icon); nothing changes when it
   is not set or not on Windows. Check the claim about `GLFW_ICON` in the GLFW sources raylib 5.5 fetches
   (`src/win32_window.c`) and write what you find. (c) `scripts/build.ps1` passes `-DPS2X_APP_ICON=<repo>\assets\icon.ico`
   when the file exists. Mark in `docs/cloud-notes.md` what must be checked on Windows (the icon in Explorer, on the
   window and in the taskbar).
20. [x] **(done 2026-12-12, cloud) The text pack checker knows the port's strings.** `tools/text_pack.py` has `PORT_KEYS = {"delete_title",
   "delete_label"}`, but `kPortStrings` in `src/mksm_overrides.cpp` now has many more (the label words `label_*`, the
   PC rows `pc_*`, `pc_save`, `pc_change`...), so a pack that translates them fails `check`. Make the checker read the
   keys from `kPortStrings` when the source is beside it (fall back to a list kept in the tool), add a test that the
   tool's list equals the source's, and update `docs/TRANSLATING.md` (the `[port]` keys, with the English text of
   each, and that the menu labels are now words a pack translates).
21. [x] **(done 2026-12-12, cloud, branch `cloud/2026-12-12-settings-tests`: `tools/tests/settings_ini_test.cpp`, `docs/research/2026-12-12-settings-review.md`) Tests for the settings file.** `src/z_settings.cpp` (`src/settings_file.h`) reads and writes
   `settings.ini`. If its parsing and writing can be built without Windows or the runtime, add a standalone test in
   `tools/tests/` (plain C++17, one compiler line, as `text_pack_test.cpp`): unknown keys and sections, comments and
   blank lines kept or dropped (say which, and do not change the behavior), CRLF, a BOM, values with spaces, the
   default of a missing key, `save()` through the temporary file. If it needs a small split (a header with the pure
   functions, not compiled on its own so the unity batches do not shift), do it byte for byte; otherwise write the
   findings to `docs/research/<date>-settings-review.md`.
22. [x] **(done 2026-12-12, cloud, branch `cloud/2026-12-12-frontend-menu-review`: `docs/research/2026-12-12-frontend-menu-review.md`, no source changed) Review of the front-end menu code (no game needed to read it).** In `src/mksm_overrides.cpp`, the section
   from `kShapeDraw` to `installFontLabels` (the shape-draw hook, the font labels, the PC Settings row and page).
   Look for: guest calls made while another guest call is in progress (`callGameFunctionF` from inside a hook), state
   left set when the Options screen is left by another path (a level start, a memory card dialog), the label string
   ring (`g_labelText`, 256 slots) reused while the font may still read an older string in the same frame, and how
   many font draws one frame queues (each label is nine draws). Write `docs/research/<date>-frontend-menu-review.md`
   (certain from the code / inferred) and fix only what is clearly wrong and cannot change what is drawn; mark the
   rest for a Windows run. This feeds the open flicker on Windows.

Added on 2026-12-12. State: v0.1.0 and v0.1.1 are released (the launcher `WuShiLauncher.exe` and its package
`WuShiRecomp-files.wspak`, `tools/make_release.py`); the update from v0.1.0 to v0.1.1 was checked by the owner. No new
release until a big update. The PS2Recomp submodule now comes from the fork `joaodvalexandre/PS2Recomp` (same pinned
commit; its branch `wushi` holds `patches/` as one commit each). Naming: the game is MKSM everywhere; the full title
only in the repository description, the README's first paragraph and the topics (search engines). On Windows, in
work: **HD textures** (`docs/QOL.md` section 1, plan in `docs/research/2026-12-11-hd-textures.md`), step 1 written as
`patches/0084-texture-pack-names.patch` on the branch `hd-textures` (not on `vu1-native`): `gs_texture_hash.h` (PCSX2's
texture names), the `PS2X_HD_PROBE` diagnostic and xxHash v0.8.3 through FetchContent; **it was never compiled**.
Tasks 18, 20, 21 and 22 above are still open.

23. [x] **(done 2026-12-12, cloud, branch `cloud/2026-12-12-patch-0084-linux`: `docs/research/2026-12-12-texture-names-review.md`; compiled unchanged, 547 tests pass, one test added; names vs the pack still need Windows) Build and test patch 0084 on Linux (base branch `hd-textures`).** Start from `origin/hd-textures`. Run
   `scripts/linux-tests.sh` (it applies every patch in order, 0084 included; the runtime's CMake now fetches xxHash
   from GitHub: if the cloud cannot reach it, clone it beside the others and pass `-DFETCHCONTENT_SOURCE_DIR_XXHASH`,
   as the script does for raylib), build, fix what does not compile (in the patch, the smallest change) and run every
   test; "texture names are made as PCSX2's replacement packs name them" must pass. Then review
   `gs_texture_hash.h` against PCSX2's own source (master, `pcsx2/GS/Renderers/HW/GSTextureCache.cpp`:
   `HashTextureLevel`, `HashCacheKey::Create`; `GSLocalMemory.h`: `GSOffset::BNHelper`; `GSClut.cpp`: `Write`,
   `Read32`, `WriteCLUT_T32_I8_CSM1`, `ReadCLUT_T32_I8`): the block order, the TBW of T8/T4 (`m_bwPg`), the
   smaller-than-a-block path, the T8 palette index swap and CSA, the name format. List every difference you find; fix
   the clear ones with a test. The proof (names that match the owner's pack) needs the game: leave it for Windows.
24. [x] **(done 2026-12-12, cloud, branch `cloud/2026-12-12-texture-names-2`, built on task 23's branch: `docs/research/2026-12-12-texture-names-more.md`, patch 0084 extended, tests pass on Linux; unproven on the game) The rest of PCSX2's texture names (base branch `hd-textures`, after 23).** In `gs_texture_hash.h`, each with
   a test built from PCSX2's code (never a game texture): (a) CT16 and CT16S palettes in CSM1 (`GSClut::Expand16` with
   TEXA, the CT16 CLUT layout) and CSM2 palettes (`WriteCLUT32_CSM2`, `WriteCLUT16_CSM2`: CBP with TEXCLUT's CBW,
   COU, COV); (b) CT16, CT16S and CT24 textures (the TEXA bits 15-31 of the name, the expanded path for formats with
   unused bits, `psm.fmsk`); (c) mipmap chains (PCSX2 appends the levels' hashes when mipmapping is used: when, and
   with which TEX1/MIPTBP); (d) region names `-rWxH` (`SourceRegion`, the CLAMP region modes). Say for each which
   PCSX2 setting changes the result (for example its mipmapping option), as the owner's pack was dumped with unknown
   settings.
25. [x] **(cloud run 2026-12-12, branch `cloud/2026-12-12-pack-index`: `gs_texture_pack_index.h`, `patches/0086`, `tools/hd_pack.py`) The pack index (base branch `hd-textures`, after 23; step 3 of the plan).** A header beside
   `gs_texture_hash.h` that reads a replacement pack: the file names of a folder, recursively, and of a `.zip` (read
   the zip's central directory with standard C++ only, no extraction), parsed with every name shape of PCSX2's
   `GSTextureReplacements::ParseReplacementName` (the research note, section 1.1: palette and no palette, regions in
   both encodings, `.png` and `.dds`, upper-case extensions; names that do not parse are counted, not fatal), into a
   map from the name's fields to the file (and, for a zip, its entry). Tests with synthetic folders and a synthetic
   zip written by the test (Python's `zipfile` layout, stored and deflated entries: only the names are read). Also
   `tools/hd_pack.py` (standard library only): `stats <folder or zip>` (count per PSM, size, palette or not, names that
   do not parse), with tests on synthetic names. Never add a pack or a texture to the repository.
26. [x] **(done 2026-12-12, cloud, branch `cloud/2026-12-12-patches-upstream`: `docs/research/2026-12-12-patches-upstream.md`, research only) The patches and upstream (research).** For each file of `patches/` (`0001` to the last), say whether it
   suits upstream PS2Recomp as it is, needs cleanup first (MKSM-only names, `MKSM_*` variables, game addresses, debug
   code), or is game-specific; group them (GS, VIF/VU, IOP and sound, threads and timing, host window and settings,
   tools) and propose the order in which to offer them, smallest and safest first. Then check how far upstream's
   `main` (`ran-j/PS2Recomp`) has moved past the pinned `e563698`: which patches still apply on `main` as they are, which
   conflict and where (do not resolve them). Write `docs/research/<date>-patches-upstream.md`. Code changes: none.
27. [x] **(done 2026-12-12, cloud, branch `cloud/2026-12-12-save-manager`: `docs/research/2026-12-12-save-manager.md`, `saves::copySlot`, `save_tool.py` `copy-slot`/`parts`/`diff`; the unlocks' place still unknown, a Windows probe is written) The launcher's save manager (design, `docs/QOL.md` section 7).** The owner wants a page in the launcher to
   manage the game's saves: the game keeps the saved games and also a second set of data (the options, the unlocks).
   From `tools/save_tool.py` and its notes (the save file `BESLES-53524`: header, options, the 0xC84-byte block, nine
   saved games), `launcher/src/` (the current saves page: backup and open folder) and `docs/MKSM.md`, write
   `docs/research/<date>-save-manager.md`: what the save holds and where (certain from the code / inferred), what the
   page would show (each saved game: character, level, progress, time; the options and unlocks), the actions (back up,
   restore, delete one saved game, reset the unlocks or the options separately, import from a PCSX2 card through
   `tools/mc_import.py`'s logic) and what each one must keep safe (the CRC, a backup before every write, never a file
   beside the save). If the parsing can live in a header without Windows (as `src/text_pack.h`), write it with a
   standalone test in `tools/tests/` that matches `save_tool.py` on synthetic files; no change to the launcher's
   window code (it needs Windows).
28. [x] **(cloud run 2026-12-12, branch `cloud/2026-12-12-enemy-sfx`, `patches/0085`, `docs/research/2026-12-12-enemy-sfx.md`; needs a Windows run) Enemy sound effects missing: the sound unit's side (research, then a diagnostic).** The owner reports that
   some enemy and boss sound effects never play (Sub-Zero's ice ball), while the player's sounds, the music and the
   menus do (`docs/MKSM.md`, "2026-12-12 - Open: enemy sound effects missing"). Compare the sound unit
   (`ps2xIOP/src/emulator/core/iop_spu2.*` after the patches, 0040 and 0074) and the libsd answers (`imports/iop_libsd.*`,
   0041) with PCSX2's SPU2 (`pcsx2/SPU2/`: voice volumes and sweeps, `V_Core`, the effects mix, noise, pitch
   modulation) and with what LIBSD.IRX does for each ordinal, and list every case where a voice the hardware would
   make audible stays silent here: volume registers in sweep mode (bit 15) or negative volumes, a voice sent only to
   the effect (wet) bus while reverb is not modelled, NON and PMON, KON and KOFF in the same tick, the order of KON
   against the voice's settings, the 48-voice limit, `sceSdProcBatch` and the other ordinals run as IOP code. For each,
   a unit test in `ps2_iop_spu2_tests` that shows the difference with a synthetic voice. Fix the clear ones as a patch
   (a missing feature behind no toggle if PCSX2 does the same; otherwise off by default). Add a diagnostic
   `MKSM_TRACE_SPU2_VOICES=1` (off by default, `[mksm-spu2]`): each KON with the core and voice, the start address,
   the raw volume registers, the pitch, ADSR1/2, the dry and wet mix bits, NON and PMON, and each voice that ends
   without having been heard (zero output for its whole life), so that a Windows run in the Sub-Zero fight shows which
   case it is. Write `docs/research/<date>-enemy-sfx.md` (certain from the code / inferred) and what to run on Windows.
