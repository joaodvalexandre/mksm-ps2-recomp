# Cloud notes - 2026-12-12, task 25 (the pack index)

Branch `cloud/2026-12-12-pack-index`, from `origin/hd-textures`.

## Done
- `patches/0086-texture-pack-index.patch`: new header `gs_texture_pack_index.h` (name parser with every shape of
  PCSX2's `ParseReplacementName`, `PackIndex`, folder scan, zip central-directory reader with zip64) and one test case
  in `ps2_gs_tests.cpp`. It applies after 0001-0085 (0085 is on `cloud/2026-12-12-enemy-sfx`; 0086 does not depend on it).
- `tools/hd_pack.py stats <folder or zip>` and `tools/tests/test_hd_pack.py`; `AGENTS.md` layout table updated.
- Linux tests (`scripts/linux-tests.sh`): ps2x_tests 547 passed, 0 failed; IOP suites pass; python tests pass.

## Left / for Windows
- Nothing uses the index yet (next step of the plan: look the names from `gs_texture_hash.h` up in it and load the PNG).
- `python tools\hd_pack.py stats Packs\replacements` on the owner's pack: expect no unparsed names, 1592 T8 + 1293 T4
  with palette, 1 CT32 (research note 2026-12-11, section 2). `scripts\build.cmd -Tests` should pass.
- Old region encoding (`r<hex64>`) split as low 32 = width, high 32 = height is a guess; check it against PCSX2 before
  relying on it. The first file wins on duplicate keys; PCSX2's rule not checked.
- Merge note: branches 23 and 24 (`patch-0084-linux`, `texture-names-2`) also change patch 0084 and `ps2_gs_tests.cpp`;
  0086's test block sits before "a 2x field keeps its own rows", so a textual conflict is possible: re-diff 0086 then.

## Board
Not changed by this run's measurements (no game run). If the board lists "HD textures: pack index", it can move to
"written and tested on Linux (names only), not used by the game yet", dated 2026-12-12, branch cloud/2026-12-12-pack-index.
