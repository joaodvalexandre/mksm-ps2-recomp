# Texture names (`gs_texture_hash.h`) against PCSX2 - review of 2026-12-12 (cloud, task 23)

Compared with PCSX2 master (shallow clone of 2026-12-12): `GSTextureCache.cpp` (`HashTextureLevel`,
`HashCacheKey::Create`, `PaletteKeyHash`, `LookupHashCache`), `GSLocalMemory.h` (`GSOffset`, `BNHelper`),
`GSClut.cpp` (`Write`, `Read32`, `WriteCLUT_T32_I8_CSM1`, `ReadCLUT_T32_I8`, `ReadCLUT_T32_I4`),
`GSTextureReplacements.cpp` (`TextureName`, `GetDumpFilename`).

Linux build: patch 0084 applies with all the others, xxHash v0.8.3 is fetched by CMake (the cloud reaches
GitHub), `scripts/linux-tests.sh` builds it first time (about 7 minutes, 2 cores). The code compiled unchanged.
`ps2x_tests`: 547 passed, 0 failed (546 before this run's new test); the three IOP suites pass.

## Matches PCSX2 (read in the source; the tests pin our side)

- Name format: `%llx-%llx-%08x` (palette) and `%llx-%08x`, lower case, no zero padding of the hashes, bits as
  `PSM | TW << 6 | TH << 10` (`TextureName`: 6, 4, 4 bits; TEXA bits are 0 for CT32 and the palette formats).
- Whole blocks: raw 256-byte blocks, row of blocks after row, through `BNHelper`. Our `blockNumber` equals it: the
  page offset `(y >> pageShiftY) * bwPg + (x >> pageShiftX)` pages of 32 blocks, `bwPg = TBW >> (pageShiftX - 6)`
  (half of TBW for T8/T4), the block from the format's table, `% 16384`. Page and block sizes (CT32 64x32 and 8x8, T8
  128x64 and 16x16, T4 128x128 and 32x16) and the table shapes (8x4, 8x4, 4x8) are the same.
- The path taken: PCSX2 unswizzles when `tw < bs.x || th < bs.y || psm.fmsk != 0xFFFFFFFF || region`. `fmsk` is
  0xFFFFFFFF for CT32, T8 and T4 (only CT24, CT16, the Z formats and T8H/T4HL/T4HH differ), so these three hash raw
  blocks, and a texture smaller than a block is expanded (palette: one byte per index, CT32: four bytes), row by
  row, padding skipped. Same as ours.
- Palette hash: XXH3-64 of the first 16 (T4) or 256 (T8) 32-bit entries of `m_buff32`, all 32 bits kept (CT24
  palettes go through the CT32 writer, so the unused byte is hashed). Streaming and one-shot XXH3 give the same
  value, and XXH3's result does not depend on the SIMD flavour.
- T8 palette: PCSX2 stores, at the CLUT load, groups `CSA & 15` to 15 as group `i` (source group through
  `clutTableT32I8`), and reads group `g` of the texture from `min(g + CSA, 15)` (the last group repeats: the
  comment in `ReadCLUT_T32_I8`). Ours reads `min(j / 16 + csa, 15)`. The "bits 3 and 4 of the index swapped"
  model puts every 16-entry group on one 16-word column of the CT32 block, which is what `WriteCLUT_T32_I4_CSM1`
  copies (checked by hand for groups 0 to 2: group 1 is block 1's first column, group 2 block 0's second column).
- T4 palette: the first 16 words of the block at CBP (an 8x2 picture), stored at group CSA and read from the same
  group, so the texture's CSA does not change the 16 hashed words.

## Differences (none fixed: each needs a decision or the game)

1. **Regions** (`-r<W>x<H>` names), **mipmaps** (`-mipN`, and the base level alone is hashed when the texture has a
   chain) and the formats CT24, CT16, CT16S, T8H, T4HL, T4HH: not handled (documented in the header). A region
   clamp in a game's TEX/CLAMP setup makes PCSX2 name the texture with a region, so some names will not match.
2. **The palette is read from GS memory at hash time**; PCSX2 hashes its copy made when the CLUT was loaded (`m_clut`,
   persistent). Two consequences: (a) the probe must snapshot at the CLUT load (TEX0 with CLD != 0 or the TEXCLUT
   write), or any later write to the CLUT's block changes the name; (b) after a load with `CSA > 0` PCSX2's groups
   below it are stale (from the previous load) and a texture with a smaller CSA reads them; ours reads the new
   memory. Equal when the load CSA is not above the texture's CSA, which is the normal case.
3. T4 palette with CSA: we ignore the texture's CSA (see above: same words), but a T4 load with `CSM == 1` after a
   CSM0 write takes PCSX2's `ReadCLUT_T32_I4_Swizzled` path (Breath of Fire DQ), not modelled. CSM2 and CT16
   palettes are not modelled (`palette()` returns false).
4. The T8 and T4 group source through `clutTableT32I8` was compared with the standard CSM1 model, not run against
   PCSX2's SIMD code (`GSVector` not built here). **Inferred**, not proven.
5. `textureHash` returns 0 for an unhandled format, which is also a possible hash; callers must test `handled(psm)`
   first (the probe does, by its own count of unhandled textures).

## Tests added (`patches/0084`, "texture hashes: CT32 and T4 blocks, small textures, palettes with CSA")

CT32 and T4 block hashes against the swizzle helpers; T8 8x8 and CT32 4x4 (smaller than a block) against the
unswizzled texels, and that the block's padding does not change the hash; the T8 palette with CSA 3 (group 0 reads
group 3, group 13 clamps), CT24 palettes read as CT32 with the high byte kept, the T4 palette, the palette hash
and the name bits. The patch was regenerated from the tree with patches 0001 to 0083 applied (the earlier version
carried CRLF/LF noise in its context).

## Needs Windows and the game

That the names equal the owner's pack (`PS2X_HD_PROBE`, `docs/research/2026-12-11-hd-textures.md`).
