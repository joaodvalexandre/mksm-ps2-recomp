# Warrior Shrine

Static recompilation of *MKSM* (PlayStation 2, PAL release `SLES-53524`) to run it natively on Windows: its MIPS
executable is translated to C++ with [PS2Recomp](https://github.com/ran-j/PS2Recomp). An unofficial fan project, not
affiliated with or endorsed by the game's publisher or developers.

**Status: the front end runs at 60 fps and the first level is reached; 3D runs at 30 to 60 fps with the right
picture, and the game has sound.** The project restarted on 2026-11-03 on upstream PS2Recomp. The PAL build boots,
runs its menus at 60 frames a second in the game's own NTSC mode with the GS drawn on the GPU (2026-11-06), loads the
first level and plays its opening cutscene and the gameplay after it (2026-11-11). The game's VU1 microcode runs
translated to C++ ahead of time and checked against upstream's exact interpreter (`tools/vu1gen`), which took 3D from
2-8 to 20-36 frames a second. The artifacts of the 3D environment are fixed (2026-12-04: a VU1 program now runs beside the
VIF, `patches/0033`). On 2026-12-05 sound was merged (an SPU2 in the IOP and libsd, `patches/0040`-`0045`), the IOP is fed in
batches (`patches/0046`) and the GS runs on its own thread (`patches/0047`): the scenes with characters went from 20 to
30-34 fps. Open: 60 fps in 3D. Movies are skipped. The previous attempt (NTSC-U
release on a heavily patched runtime) is kept in the branch `archive/ntsc-waffle-runtime`; what it taught about the
game is summarized in the [research log](docs/MKSM.md).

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
- [ran-j](https://github.com/ran-j) and the contributors of [PS2Recomp](https://github.com/ran-j/PS2Recomp), the
  recompiler and runtime this port is built on.

## License

GPL, see [LICENSE](LICENSE). PS2Recomp has its own license in the submodule.
