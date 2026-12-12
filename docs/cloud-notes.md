# Cloud notes - 2026-12-12, task 23 (patch 0084 on Linux, review of the texture names)

Branch `cloud/2026-12-12-patch-0084-linux`, from `origin/hd-textures`.

## Done (verified by tests on Linux)
- `scripts/linux-tests.sh` builds with patch 0084 (xxHash fetched by CMake works in the cloud): no compile error,
  `ps2x_tests` 547 passed, 0 failed, the three IOP suites pass.
- `patches/0084-texture-pack-names.patch` regenerated (tree with 0001-0083 applied + 0084 + one new test).
- `docs/research/2026-12-12-texture-names-review.md`: gs_texture_hash.h against PCSX2 master. Nothing clearly wrong;
  differences listed (regions, mipmaps, other formats, palette read at hash time, CSM2/CT16 palettes).

## Left
- Task 24 (the other names), 25 (pack index) follow on this branch's work. The fork's branch `wushi` needs 0084
  refreshed from `patches/` (the test hunk changed).
- Inferred, not run: the T8 CLUT group order equals PCSX2's SIMD tables.

## Verify on Windows
- `scripts\build.cmd -Tests`: the new test "texture hashes: CT32 and T4 blocks, ..." and "texture names are made as
  PCSX2's replacement packs name them" pass.
- The names against the owner's pack: `PS2X_HD_PROBE` (see `docs/research/2026-12-11-hd-textures.md`): a few hundred
  full matches in a level, none false.

## Board
Nothing changes: no measurement; the names are still unproven on the game. (No artifact tools in this run: the
board's HD-textures line stays "not verified".)
