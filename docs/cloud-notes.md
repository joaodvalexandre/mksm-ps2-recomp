# Cloud notes - 2026-12-12, task 24 (the rest of PCSX2's texture names)

Branch `cloud/2026-12-12-texture-names-2`, from task 23's branch `cloud/2026-12-12-patch-0084-linux` (task 24 needs it;
it is not in `hd-textures` yet: merge that branch first).

## Done (verified by tests on Linux)
- `patches/0084-texture-pack-names.patch` regenerated: `gs_texture_hash.h` now has CT24/CT16/CT16S textures with TEXA,
  regions, mipmap chains, 16-bit and CSM2 palettes (`paletteFull`), names with `-rWxH` and `-mipN`. Applies from the pinned
  tree after 0001-0083; `scripts/linux-tests.sh`: `ps2x_tests` 548 passed, 0 failed; IOP suites pass.
- `docs/research/2026-12-12-texture-names-more.md`: each case against PCSX2's code, and the settings that change names.

## Left
- Task 25 (pack index) is next. The probe in `gs_parallel_backend.cpp` still uses only the CT32/T8/T4 CSM1 path: it should
  pass TEXA, CLAMP, MIPTBP and TEXCLUT from the draw to use the new functions.
- Refresh the fork's branch `wushi` from `patches/` (0084 changed).
- Not modelled: T8H/T4HL/T4HH, Z formats, stale CLUT slots, the swizzled T4 path.

## Verify on Windows
- `scripts\build.cmd -Tests`: "texture names: CT24 and CT16 textures, regions, mipmap chains, 16-bit and CSM2 palettes"
  passes. Names against the owner's pack: `PS2X_HD_PROBE`, not yet wired to the new functions.

## Board
No artifact tools in this run. Nothing to change: no measurement, names still unproven on the game (HD-textures line
stays "not verified"; optionally add "names for CT16/CT24, regions, mips written and tested on Linux").
