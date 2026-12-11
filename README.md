<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/logo-white.png">
    <source media="(prefers-color-scheme: light)" srcset="assets/logo-black.png">
    <img src="assets/logo-black.png" alt="Wu Shi Recomp logo" width="200" height="200">
  </picture>
</p>

<h1 align="center">Wu Shi Recomp</h1>

<p align="center"><b>A native PC recompilation of MKSM</b><br>PlayStation 2 &rarr; Windows, by static recompilation</p>

<p align="center">
  <img src="https://img.shields.io/badge/game-MKSM-8b1a1a" alt="Game: MKSM">
  <img src="https://img.shields.io/badge/console-PlayStation%202-003791" alt="Console: PlayStation 2">
  <img src="https://img.shields.io/badge/region-PAL%20SLES--53524-555" alt="Region: PAL SLES-53524">
  <img src="https://img.shields.io/badge/platform-Windows-0078d4" alt="Platform: Windows">
  <img src="https://img.shields.io/badge/graphics-Vulkan-ac162c" alt="Graphics: Vulkan">
  <img src="https://img.shields.io/badge/language-C%2B%2B20-00599c" alt="Language: C++20">
  <img src="https://img.shields.io/badge/status-playable-2e7d32" alt="Status: playable">
  <img src="https://img.shields.io/badge/license-GPL--3.0-green" alt="License: GPL-3.0">
</p>

Wu Shi Recomp is a native PC port of *Mortal Kombat: Shaolin Monks* (MKSM; PlayStation 2, PAL release `SLES-53524`)
for Windows, made by static recompilation: the game's MIPS executable is translated to C++ with
[PS2Recomp](https://github.com/ran-j/PS2Recomp), and the PS2's hardware is rebuilt around it. No emulator is needed:
it runs at 60 fps with Vulkan graphics, widescreen, a sharper resolution option, PC settings and a launcher.
It is an unofficial fan project, not affiliated with or endorsed by the game's publisher or developers.

**Download:** get `WuShiLauncher.exe` from the [latest release](https://github.com/joaodvalexandre/wushi-recomp/releases/latest),
put it in a folder of its own and run it; it installs the game from your own disc image and keeps itself up to date.

| | |
|---|---|
| **Game** | MKSM (PS2, PAL, `SLES-53524`) |
| **Runs on** | Windows, with a Vulkan GPU |
| **Method** | Static recompilation of the R5900 code, the VU1 and VU0 microcode translated ahead of time, an SPU2 in the IOP, the GS drawn by paraLLEl-GS |
| **You need** | Your own copy of the game (no game files are in this repository) |
| **Research log** | [docs/MKSM.md](docs/MKSM.md) |

**Status (2026-12-09): the game is playable.** Every room of the game's debug Map Select has been through a pass and
holds 60 fps outside the 2-4 s room loads, the in-game cutscenes and the movies play, and the sound is clean by ear
(the sound unit mixes at 48 kHz on a thread of its own). What it took, in short: the game's VU1 and VU0 microcode runs
translated to C++ ahead of time and checked against upstream's exact interpreter (`tools/vu1gen`); a VU1 program runs
beside the VIF as on the console (`patches/0033`), which fixed the 3D artifacts; the GS (paraLLEl-GS, Vulkan), the VIF1
and GIF DMA and the IOP each run on a thread of their own; an SPU2 in the IOP and libsd give the game its sound; the
game's own cutscene and movie code runs (`patches/0071`-`0073`). Open: a few small things (see
[docs/QOL.md](docs/QOL.md) for the to-do list) and a full playthrough. The project restarted on 2026-11-03 on
upstream PS2Recomp. The previous attempt (NTSC-U release on a heavily patched runtime) is kept in the branch
`archive/ntsc-waffle-runtime`; what it taught about the game is summarized in the [research log](docs/MKSM.md).

You need your own copy of the game. No game files, and no code generated from them, are in this repository.

## How it works

- `PS2Recomp` (submodule, pinned) parses the ELF, translates every function to C++ and provides the runtime (EE
  kernel, GS, VU, IOP emulation for the disc's IRX modules, pad, file system).
- `config/recomp.toml` tells the recompiler which functions are runtime stubs, entry points and patches for this ELF.
- `src/mksm_overrides.cpp` is the game override module: address bindings and replacements for this build.
- `patches/` holds the few recompiler fixes the game needed, each with a test, meant to go upstream.

## Building and running

See [AGENTS.md](AGENTS.md): extract the disc into `game\`, run `scripts\build.cmd`, then `scripts\run.cmd`.

## Credits

- [ermaccer](https://github.com/ermaccer), for [MKSMHook](https://github.com/ermaccer/MKSMHook): the way into the
  game's own debug menu (rewriting the pause menu's Continue entry) comes from it. The PAL addresses were worked out
  from its US ones, and `MKSM_DEBUG_MENU=1` uses that menu's Map Select to test the game room by room.
- [TheSampaio](https://gbatemp.net/members/thesampaio.671890/), for the HD texture pack (2886 textures at 4x), which
  the launcher downloads from a mirror in [mksm-mods](https://github.com/joaodvalexandre/mksm-mods); the pack is their
  work and is not part of this repository.
- [OAleex](https://github.com/OAleex), for [OpenShao](https://github.com/OAleex/OpenShao), the game's Xbox
  recompilation: the design of the native settings pages and of drawing the menu label pictures as text in the
  game's font comes from it, and its catalogue of the label bitmaps' CRCs (the PS2 clips have the same ones) gives
  the labels of all five languages. Ideas and data only; the PS2 code is this project's own.
- [ran-j](https://github.com/ran-j) and the contributors of [PS2Recomp](https://github.com/ran-j/PS2Recomp), the
  recompiler and runtime this port is built on.

## License

GPL, see [LICENSE](LICENSE). PS2Recomp has its own license in the submodule.
