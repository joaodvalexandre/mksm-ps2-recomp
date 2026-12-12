# Guide for agents and contributors

Port of *MKSM* (PS2, PAL `SLES-53524`) by static recompilation with upstream
[PS2Recomp](https://github.com/ran-j/PS2Recomp), used as a pinned submodule. The repository holds only what is
specific to the game: its recompiler configuration, its override module, a few small recompiler patches, the
scripts and the research log ([`docs/MKSM.md`](docs/MKSM.md)). No game files and no generated code are committed.

## Layout

| Path | What |
|---|---|
| `PS2Recomp/` | PS2Recomp, submodule from the project's fork [joaodvalexandre/PS2Recomp](https://github.com/joaodvalexandre/PS2Recomp) (kept level with upstream `ran-j/PS2Recomp`), pinned at the upstream commit in `scripts/common.ps1` (`$PS2RecompCommit`); the fork's branch `wushi` is that commit plus each patch of `patches/` as a commit of its own (to send them upstream and reuse them in other recomps; `patches/` stays what the build applies, refresh the branch after a patch changes) |
| `patches/` | small patches applied on the submodule at build time, in name order (`NNNN-topic.patch`), each with a test in `ps2xTest` (the IOP's also in `ps2xIOP/tests`; `scripts\build.cmd -Tests` runs both, and `tools/vu1gen`'s `vu1n_tests`) |
| `config/recomp.toml` | the recompiler configuration for `SLES_535.24` (`@ELF@`, `@MAP@`, `@OUT@` are filled by the build) |
| `src/` | the game override module, copied next to the generated code: `mksm_overrides.cpp` (bindings, replacements, diagnostics), `vu1_runtime.cpp` (runs the translated VU1 programs), `vu0_runtime.cpp` (the translated VU0 microprograms), `trace_gs_dump.cpp` (`MKSM_GS_DUMP`), `z_discord_presence.cpp` (`MKSM_DISCORD_APP_ID`), `z_settings.cpp` (`settings.ini`), `z_settings_menu.cpp`
  (the F2 overlay menu). The runner compiles the folder in unity batches in name order: give a new file a name that sorts after `sub_*`, or every batch shifts and the whole game recompiles |
| `scripts/` | `build.cmd` (everything), `run.cmd` (run with a time limit) |
| `game/` | the extracted PAL disc (git-ignored): `SLES_535.24`, `SYSTEM.CNF`, `IOP\`, the data files |
| `docs/MKSM.md` | research log: what was tried, with what result, and the next steps |
| `tools/ee_disasm.py` | disassembler for the game ELF (capstone), with the names of the generated code and of the configuration |
| `tools/mc_import.py` | copies a save from a PCSX2 memory card image into `game/mc0` (`--as BESLES-53524` for a US save); the cards go in `saves/` (git-ignored) |
| `tools/missing_targets.py` | lists the direct calls and tail jumps whose target has no generated function (run after a build) |
| `tools/save_tool.py` | inspects and repairs the save file `BESLES-53524`: `info`, `verify`, `fix-crc`, `delete <n>`, `backup` (every write makes a `.bak-<time>` copy first, in `saves/backups/`: a file beside the save makes the game call it corrupt); tests in `tools/tests/` (`python -m unittest discover -s tools/tests`) |
| `tools/text_pack.py` | checks a text pack (`check <pack> [--base <template>]`) and lists changed ids between two templates (`diff`); tests in `tools/tests/` (`python -m unittest discover -s tools/tests`) |
| `src/text_pack.h` | the text pack parser (decode/encode of a value, `parseTextPack`), no Windows dependencies; included by `mksm_overrides.cpp`; tested on Linux by `tools/tests/text_pack_test.cpp` (`g++ -std=c++17 -I src tools/tests/text_pack_test.cpp`) |
| `tools/hd_pack.py` | statistics of a texture replacement pack in PCSX2's format (a folder or a `.zip`, names only): `stats <pack>` counts the textures per format, with and without palette, regions, duplicates and the names that do not parse; tests in `tools/tests/`; the C++ side is `gs_texture_pack_index.h` (`patches/0086`) |
| `tools/menu_labels.py` | builds menu label pictures in the game's lettering for any text (translations, new menu entries): letters cut from an HD pack's labels (`Packs/replacements`), a fallback font for the missing ones (`Packs/fonts/Cinzel.ttf`); `glyphs`, `render`, `compare`, `sheet`; the output is game art, kept in `Packs/` (see `docs/research/2026-12-10-menu-labels-and-font.md`) |
| `launcher/` | the launcher (`WuShiLauncher.exe`, C++ with raylib and Dear ImGui): Play, the settings of `settings.ini` (table and format shared with the game: `src/settings_ini.h`), the first-run install from a disc image in its `games` folder, the game's own sound settings (written into the save), the saves, the mods and the HD pack download (from `joaodvalexandre/mksm-mods`), Add to Steam, the updates (a release is `WuShiLauncher.exe` and the package `WuShiRecomp-files.wspak`, made by `tools/make_release.py`; the game's program and DLLs go in `bin\`; only the changed files' byte ranges are downloaded, the release checksum is kept in `bin\release.txt`; at start the launcher asks when a new release is out: Update, Remind me later, Never remind me, `launcher.update_reminders`); with "Close when the game starts" it hides while the game runs and opens again when it closes (`launcher.reopen_after_game`, a Steam start too); a single exe that makes its folder around it on its first start; `scripts\build.cmd` builds it after the game (`-LauncherOnly` alone) into `PS2Recomp\out\build-launcher`; tests `launcher_tests` (run by `-Tests` and `-LauncherOnly`); game pictures only from `Packs` at run time |
| `tools/make_icon.py` | writes the game's icon `assets/icon.ico` (16 to 256 px) from the colour logo `assets/logo-1024.png`; the build puts it in the executable as the resource `GLFW_ICON` (`scripts/app-icon.cmake`), which GLFW's window class loads, so the file, the window and the taskbar show it; test in `tools/tests/` |
| `tools/return_targets.py` | lists the return addresses of calls that fall inside another function without a resume point (run after a build; fix with an entry point in `config/recomp.toml`) |
| `tools/vif1_dump.py` | decodes a recording of raw VIF1 data (the `MKVD` format): the commands, a summary, and the UNPACKs between program launches (`--launches`) |
| `tools/gs_dump.py` | decodes a `MKSM_GS_DUMP` recording: the uploads and the draw batches of a frame with their GS state, the mipmap state (`--mip`), the vertices of a batch (`--verts`), and as pictures the textures (`--textures`) and the buffers drawn into (`--targets`) |
| `config/vu1_images.txt` | the game's VU1 program images for `tools/vu1gen`: ELF addresses, hashes, entry points (addresses only) |
| `config/vu0_images.txt` | the game's VU0 microprogram image for `tools/vu1gen` (assembled from ELF pieces), its hash and VCALLMS entries (addresses only) |
| `tools/vu1gen/` | ahead-of-time translator of the game's VU1 programs: generator, runtime helpers, `vu1difftest` against upstream's interpreter. `scripts\build.cmd` translates the images from the ELF during the build (into the build folder, never committed) and links them into the runner; state, commands and measurements in its `PROGRESS.md` |

## Rules

- **PS2Recomp stays upstream.** Game-specific behavior goes to `src/mksm_overrides.cpp` (upstream's game override
  hooks: `PS2_REGISTER_GAME_OVERRIDE`, `bindAddressHandler`, `replaceFunction`). A change to the recompiler or the
  runtime is a patch in `patches/`, as small as possible, marked `// MKSM:` in the code, with a regression test, so
  that it can be submitted upstream. Prefer fixing upstream over working around it in the override module.
- **Editing or adding a patch**: `git -C PS2Recomp checkout -f <pinned>` and `git -C PS2Recomp clean -fdq -e out
  -e ps2xRuntime/src/runner -e ps2xRuntime/include/ps2_recompiled_functions.h -e ps2xRuntime/include/ps2_recompiled_stubs.h`
  (without the last three the generated game code is deleted and the next build generates it again), apply the earlier patches with `git -C PS2Recomp apply --ignore-whitespace`, make the change, then
  `git -C PS2Recomp diff > patches/NNNN-topic.patch`. `scripts\build.cmd` re-applies all of them from the pinned
  tree on every build.
- **Diagnostics** are optional, enabled by an environment variable (`MKSM_*`), tagged `[mksm-...]` in the log,
  documented in `docs/MKSM.md` and removed once the problem is solved.
- **Research log**: add what was tried and the result to `docs/MKSM.md`; a clean log does not prove the game is
  playable, record exactly what was verified.
- English only, in code, comments, commits and documentation.
- Never commit game files (ISO, ELF, IRX, `.WAD`, `.SFD`), generated code, memory captures or microcode dumps.
  `game/` and `PS2Recomp/out/` are ignored.

## Building and running (Windows)

1. Visual Studio 2022 or later with the C++ tools, CMake and Ninja (the Visual Studio installer provides them).
2. Extract the PAL disc into `game\` (7-Zip: `7z x "<image>.iso" -ogame`).
3. `scripts\build.cmd`: the **quick profile** (default; RelWithDebInfo, debug info, the generated game code at `/O1`
   and the runtime at `/O2` (`scripts/quick-profile.cmake`), no whole-program optimization, 8 jobs) builds the
   tools, generates the C++ from the ELF when the configuration or the ELF changed, and builds the runner into
   `PS2Recomp\out\build-quick`. `scripts\build.cmd -Release` builds the
   optimized profile into `out\build-release` (still without LTO: `patches/0002-lto-option.patch`). Other
   switches: `-Jobs n`, `-ToolsOnly`, `-Regenerate`, `-Reset` (check out and patch the submodule again), `-Tests`.
   Only what changed is rebuilt: the submodule is left alone while it is the pinned commit plus the patches, and
   regenerated functions are copied only when their content differs. Logs in `logs\build.log`. The GS is drawn on
   the GPU by upstream's paraLLEl-GS backend (Vulkan, `patches/0026`); the build keeps a paraLLEl-GS checkout in
   `PS2Recomp\out\parallel-gs` (cloned on the first build, about 216 MB).
4. `scripts\run.cmd [seconds]` runs the quick build (`-Release` for the other); the game's output goes to
   `logs\run.log` and `logs\run_err.log`. Set `MKSM_ISO` to the disc image path (kept outside the repository)
   for the sector reads the game does outside the extracted files; the image is never part of the build.
   `scripts\screenshot.ps1` saves a PNG of the game window. `PS2X_SHOT_DIR=<folder>` (with `PS2X_SHOT_EVERY=<seconds>`, 4 by
   default) saves the picture itself every few seconds from inside the game (`patches/0061`), which also works with the
   screen locked or the window covered, where a capture of the window comes out white.
   The window title is "WuShi Recomp" (`patches/0079` keeps it plain); `MKSM_FRAME_INFO=1` shows a small frame panel in the top right corner (the game's displayed frames and the window's, rates, worst interval and a graph; F3 hides it), a diagnostic of the frame-rate work; the window draws once per vertical blank of the game with vertical sync (`patches/0080`; `MKSM_PACING=timer` keeps raylib's 60 Hz timer; the setting `display.framerate`, `MKSM_FRAMERATE=120|240|monitor`, raises the window's limit, with vertical sync up to the monitor's refresh rate, while the game stays at 60); with `PS2X_DEBUG_PANEL=1`, `F1` hides
   and shows upstream's runtime debug panel (registers, threads, IOP, RPC history, GS, logs), which starts hidden
   (`patches/0012`; without the variable F1 does nothing, `patches/0082`: a player never opens it).
   The game's movies (CRI Sofdec) play, decoded by FFmpeg (`patches/0072`, `0073`); `MKSM_SKIP_MOVIES=1` skips
   them, as the pad scripts below expect. The boot and Load Game show no message boxes and skip the waits made for a console card (autosave notice, save data checks; on the first start, with no save, the
   game's "create save data?" question is answered Yes, so it makes its save file itself;
   `MKSM_BOOT_MESSAGES=1` keeps them, as the pad scripts below, written before 2026-12-11, expect: their second Cross
   closes the notice). Diagnostics
   of the override module (`MKSM_TRACE_*`, `MKSM_PROFILE`, `MKSM_PAD_SCRIPT`) are described in `docs/MKSM.md`.
   The game runs in its own NTSC mode, 60 frames a second (`MKSM_VIDEO=pal` keeps the disc's PAL mode, 50 Hz).
   The VU1 microcode runs translated to C++ (`src/vu1_runtime.cpp`, `tools/vu1gen`): `MKSM_VU1=0` runs upstream's
   interpreter instead, `MKSM_VU1=verify` runs the interpreter and compares the translation with it on every launch,
   `MKSM_VU1=verify:<n>` runs the translation and checks one launch in n against a second interpreter at full speed
   (`[mksm-vu1]` lines; `MKSM_VU1_DUMP=<folder>` saves the launches that differ for `vu1difftest`,
   `MKSM_VU1_STATS=1` prints the launch counts every 10 s).
   The VU0 microprograms (VCALLMS) run translated too (`src/vu0_runtime.cpp`, `patches/0054`): `MKSM_VU0=0`,
   `MKSM_VU0=verify`, `MKSM_VU0=verify:<n>` and `MKSM_VU0_STATS=1` work as their VU1 counterparts (`[mksm-vu0]` lines).
   `MKSM_VU0_IMAGE_DIR=<folder>` saves any VU0 micro memory that is not translated, to add it to `config/vu0_images.txt`.
   `MKSM_TRACE_ROOM=1` logs every room change (`[mksm-room]`: map number, area, name).
   `MKSM_TRACE_NODE_LOOP=1` guards the two bone-parent walks against a looping list (`[mksm-nodeloop]`, see `docs/MKSM.md`).
   PC settings live in `settings.ini` beside the game folder (`MKSM_SETTINGS=<file>` names another; environment
   variables still override it): the pause menu's Game Options has PC rows after the game's own, the main menu's
   Options a "PC Settings" row and page (`MKSM_PC_OPTIONS=0` removes both), with `MKSM_SETTINGS_MENU=1`, F2 opens the
   port's overlay menu (`patches/0076`; a developer's tool, players have the launcher and the game's menus). The front end's label pictures are drawn as text in the game's font (`MKSM_FONT_LABELS=0` keeps
   the pictures; `MKSM_TRACE_LABELS=1` logs each clip bitmap drawn, `[mksm-labels]`: clip, bitmap, CRC, box; `=2` dumps every
   shape of every Options frame).
   `MKSM_HOST_PAD=0` makes the game ignore the real controller and keyboard (a pad script still presses), for test runs beside another program.
   The game's text is reworded for a PC game where it names the PS2's hardware (memory card, MEMORY CARD slot, console,
   DUALSHOCK 2); `MKSM_PC_TEXT=0` keeps the original. `MKSM_LANGUAGE=en|fr|it|de|es` picks one of the disc's text sets (the words
   only: the game itself stays English, its splash screens, menu pictures and voices);
   any other code reads the text pack `Packs/lang/<code>.txt` (a translation, any string length; `MKSM_LANG_DIR` moves
   the folder), and `MKSM_TEXT_EXPORT=<absolute file>` writes the loaded text as a pack template (`docs/TRANSLATING.md`). The main menu has a Continue row that loads the last played saved game (`continue.txt` beside `settings.ini`; `MKSM_CONTINUE=0` removes it; highlighted, it shows the save's character and progress), and greys out Load Game while no slot is used; a last row Quit Game closes the game (`MKSM_CONTINUE=0` removes both rows). Square on the Load Game screen deletes the highlighted saved game
   (after a No/Yes dialog; the file in `game\mc0` is rewritten).
   `MKSM_CLASSIC=1` (`game.classic`) is Classic mode: the game as it was made, none of the port's changes to its menus
   and text (it sets `MKSM_PC_TEXT=0`, `MKSM_CONTINUE=0`, `MKSM_FONT_LABELS=0`, `MKSM_PC_OPTIONS=0` and
   `MKSM_BOOT_MESSAGES=1` where they are not set, and turns off the deletion of saved games).
   `MKSM_DISCORD_APP_ID=<id>` shows the game in Discord's Rich Presence (`patches/0067`). Diagnostics from the cloud
   runs: `PS2X_TRACE_GUEST_WRITES=1` (what wrote near a bad branch target, `patches/0064`), `PS2X_TRACE_EE_TRANSFERS=1`
   (the EE's thread-switch unwinds a second, `patches/0066`).
   To reach 3D without touching the keyboard (with `MKSM_SKIP_MOVIES=1`):
   `MKSM_PAD_SCRIPT=6:cross,9:cross,16.5:start,19.5:cross,22.5:cross,26:cross,29.5:cross` (seconds and buttons)
   loaded the first level at 30 s and started its opening cutscene at 42 s; on 2026-12-09 the title screen came
   later than 16.5 s and the script missed it (the save-load script of 2026-12-07 in `docs/MKSM.md` presses Start
   at 26 s). A press ending in `@2` (`45:start@2`) is made on the second pad port only (`patches/0081`; Ko-op's
   "Player 2 press START"). `MKSM_UNLOCK_ALL=1` unlocks every character of the character select, in memory only (for
   tests of the Versus screen). `MKSM_DEBUG_MENU=1` makes the first entry of the
   pause menu (Select in a level) open the game's own debug menu: Map Select loads any room, plus god mode, warp and
   reload. Run one instance of the game at a time and
   no build beside it when the frame rate is being read. `MKSM_GS_DUMP=<file>` with `MKSM_GS_DUMP_TICKS=<a>:<b>`
   records the GIF packets of a range of vertical blanks for `tools/gs_dump.py` (`MKSM_GS_DUMP_VRAM=<n>` adds the GS
   memory every n packets, which shows every buffer as it is drawn; the file grows by 4 MB a record).
   Sound (`patches/0040` to `0045`; runs in the game since 2026-12-05, see `docs/MKSM.md`): the IOP's sound
   unit plays through a 48 kHz stream of the default audio device, 60 ms buffered (`PS2X_AUDIO_LATENCY=<ms>`);
   `PS2X_AUDIO=0` turns the output off (the sound unit still runs, on the host clock). On a surround device the sound
   stays in the front left and right speakers (`patches/0078`; `PS2X_AUDIO_UPMIX=1` spreads it over all, miniaudio's
   default). The music driver's refill runs under the driver's own lock (the right channel no longer slips a ring lap
   and crackles; `MKSM_ADX_REFILL_LOCK=0` leaves the driver as it is). `MKSM_TRACE_AUDIO=1` logs the
   output's state every 5 s (`[mksm-audio]`, with a `spu2:` line of blocks fetched and repeated, holds and the frame
   rate), `MKSM_AUDIO_WAV=<file>` records what the sound unit mixed,
   `MKSM_TRACE_LIBSD=1` logs the sound drivers' libsd calls.
   `MKSM_TRACE_SPU2_VOICES=1` logs each key-on with its registers, each voice that ends unheard and any SPU2 register write made by IOP code (`[mksm-spu2]`, `patches/0085`); `PS2X_SPU2_WET_AS_DRY=1` mixes effect-bus-only voices dry; `PS2X_SPU2_SWEEP=0` applies voice volume sweeps at once.
   The picture is drawn on the GPU (a Vulkan GPU is needed; `PS2X_GS_BACKEND=cpu` draws it on the CPU, much slower),
   one field per vertical blank, and the fields are woven into full height on the CPU as with the CPU backend.
   The backend runs on its own thread (`patches/0047`, as PCSX2's MTGS; `PS2X_GS_THREAD=0` keeps it on the game
   thread). VIF1 and GIF DMA, with the VU1 programs,
   run on a worker thread too (`patches/0059`, as PCSX2's MTVU; `PS2X_VIF1_THREAD=0` keeps them on the game thread). The IOP
   (with the sound unit it feeds) runs on a thread of its own as well, on the host clock when the game thread falls
   behind (`patches/0062`; `PS2X_IOP_THREAD=0` keeps it on the game thread). Options of the GPU backend: `PS2X_GS_SSAA=2|4|8|16` super-samples the drawing, and
   `PS2X_GS_RESOLUTION=2` (`display.resolution`) draws the picture twice as wide and sharp, still woven from its two
   fields (4 samples or more, `patches/0083`). The picture is 4:3 in a resizable window, scaled with
   bilinear filtering; `MKSM_ASPECT=16:9` (any `<w>:<h>`) or `MKSM_ASPECT=window` widens it and the game's 3D view
   while the 2D screens (menus, HUD, their backgrounds) are drawn in a 4:3 box in the middle (`MKSM_WIDE_2D=anchor`
   keeps them at their anchors, the layout still in work; `MKSM_WIDE_2D=stretch` stretches them); F4 steps
   through the aspect ratios and F11 switches fullscreen (`display.fullscreen`, `MKSM_FULLSCREEN=1`), both saved,
   `MKSM_FILTER=nearest` scales with nearest sampling, `MKSM_DEINTERLACE=0` shows the fields one by one.
   `MKSM_MONITOR=<n>` opens the window on monitor n (1 the primary, 2 and up the others from left to right) with its
   console window beside it; `MKSM_VOLUME=<percent>` sets the sound volume (raylib's master volume).
   Keyboard (upstream's mapping): X or Space is cross, C circle, Z square, V triangle, Enter start, Tab select,
   the arrows or WASD the directional pad, Q and E L1 and R1, the Shift keys L2 and R2; Esc closes the window. A
   gamepad works too.
