# The rest of PCSX2's texture names (task 24, cloud, 2026-12-12)

Read in PCSX2 master (shallow clone of 2026-12-12): `GSTextureCache.cpp` (`HashTextureLevel`, `HashCacheKey::Create`,
`SourceRegion`, `PaletteKeyHash`), `GSTextureReplacements.cpp` (`TextureName`, `CreateTextureName`, `GetDumpFilename`,
the `TEXTURE_FILENAME_*` formats), `GSClut.cpp` (`Write`, the `WriteCLUT*` family, `Read32`, `Expand16`, `ReadCLUT_T32_I8`),
`GSBlock.h` (`Expand24to32`, `Expand16to32`), `GSLocalMemory.cpp` (the `psm_t` table: `fmt`, `fmsk`, `bs`, `pal`),
`GSState.cpp` (`GetTex0Layer`), `GSRendererHW.cpp` (where `lod` and the region are made). Built on the work of task 23
(`2026-12-12-texture-names-review.md`). Everything here is code in `gs_texture_hash.h` (patch 0084) with a test in
`ps2_gs_tests.cpp` that builds the expected value from the swizzle helpers or from the formulas written out by hand.

**What is certain** is what the code of PCSX2 says, read line by line; **what is inferred** is marked. Nothing here was
run against the game or PCSX2 itself: the proof (names equal to the owner's pack) needs `PS2X_HD_PROBE` on Windows.

## (a) Palettes

`GSClut::Read32` fills `m_buff32` (the 32-bit entries that `PaletteKeyHash` hashes: 16 or 256 words) from `m_clut`
(16-bit halves, 4096 of them), which `Write` filled as the loading TEX0 says. Four cases beyond CSM1 CT32/CT24 (done in
task 23):

- **CT16 and CT16S, CSM1** (`WriteCLUT16_I8_CSM1`, `WriteCLUT_T16_I8_CSM1`, `WriteCLUT_T16_I4_CSM1`): the source is the raw
  memory at `CBP` (block `CBP`, 2 blocks for T8, the first 32 bytes for T4), not the CT16 picture; the entries are
  reordered with `clutTableT16I8` (the first 32 entries: halfwords 0 2 8 10 16 18 24 26 4 6 12 14 20 22 28 30 1 3 9 11 ...,
  repeated 32 further for each group of 32) and `clutTableT16I4` (the first 16 of it). I checked that the table is what the
  SIMD shuffles of `WriteCLUT_T16_I8_CSM1` (`sw16`, `sw32`, `sw16`) produce, by emulating them (the test does it too). Stored
  at `m_clut + (CSA << 4)` (CSA not masked to 15 for 16-bit: up to 31). `Read32` reads the same place and runs `Expand16` with
  TEXA: RGB555 to the top 5 bits of each byte (`(c << 3) & 0xf8`, `(c << 6) & 0xf800`, `(c << 9) & 0xf80000`, no bit
  replication), alpha TA1 if bit 15 is set else TA0, and 0 for the colour 0 when AEM is set. So the palette hash depends on
  TEXA, which is not in the name of a palette texture (`TEXA` bits are 0 when `psm.pal > 0`).
- **CSM2, 32-bit** (`WriteCLUT32_CSM2<n>`): entry `i` is the word at `(COU * 16 + i, COV)` of a CT32 picture of width `CBW`
  at `CBP` (swizzled addressing, so a 256-entry row crosses pages: with `CBW = 2` the page after the 2nd is the next row's
  first), written as `clut[i] = lo16`, `clut[i + 256] = hi16` at `m_clut + ((CSA & 15) << 4)`. `ReadCLUT_T32_I8` reads group
  `g` from `min(16 * g + (CSA & 15) * 16, 240)`: the last group repeats. Because the write is shifted by the CSA too, a load
  and a texture with the same CSA > 0 read loaded groups `0 .. 15 - CSA` then the last loaded group again (the test
  checks it). T4 reads 16 words from the CSA group.
- **CSM2, 16-bit** (`WriteCLUT16_CSM2`, `WriteCLUT16S_CSM2`): halfword `(COU * 16 + i, COV)` of a CT16 (CT16S: `blockTable16S`)
  picture of width `CBW`, stored at `CSA << 4`, expanded as above.
- The T4 palette with `TEX0.CSM == 1` after a CSM0 write (Breath of Fire DQ) takes `ReadCLUT_T32_I4_Swizzled`: **not
  modelled**; the header's CSM2 path needs the load and the texture to use CSM2 both.

`paletteFull` (header) does all of these on a simulated `m_clut` (1024 halfwords with a "written" flag per slot) and
returns false when the read touches a slot the load never wrote, that is when PCSX2 would show the palette of an earlier
load. It assumes what a game does in practice: one TEX0 (CBP, CPSM, CSM, CSA) that both loads the palette (CLD) and draws.

## (b) CT16, CT16S and CT24 textures

`psm.fmsk` is `0x00FFFFFF` for CT24 and `0x80F8F8F8` for CT16/CT16S (all ones for CT32, T8, T4), so `HashTextureLevel` takes
its expanding branch: the readers `ReadTexture24` / `ReadTexture16(S)` produce RGBA8888 (`Expand24to32<AEM>`: the 24 bits
with TA0 as alpha, 0 if AEM and the colour is 0; `Expand16to32<AEM>`: as above with TA1/TA0 by bit 15), `pitch` is the
row of the block-aligned rectangle and the hash goes over `th` rows of `tw * 4` bytes. XXH3 streaming is the same for
any chunking, so the header feeds row by row. Layouts: CT16 and CT16S pages of 64x64 texels, blocks 16x8, `blockTable16` /
`blockTable16S` (8 rows by 4 columns), columns of 16x2 texels (64 bytes), address
`block * 256 + ((y >> 1) & 3) * 64 + columnTable16[y & 1][x & 15] * 2`; CT24 is CT32's layout.

The name's bits (`HashCacheKey::Create`: `TEXA.U64 & 0x000000FF000080FF` when `psm.pal == 0 && psm.fmt > 0`, i.e. CT24,
CT16, CT16S; `TextureName`: PSM 6 bits, TW 4, TH 4, one unused bit (was TCC), `TA0` 8 bits at 15, `AEM` at 23, `TA1` at
24): the header's `bits(tex0, texa)`. TA1 is kept for CT24 too although CT24 never uses it. Example: CT16 32x16 with
TA0 0x20, AEM 1, TA1 0x7f: `PSM | 5 << 6 | 4 << 10 | 0x20 << 15 | 1 << 23 | 0x7f << 24`.

Not handled: T8H, T4HL, T4HH (`fmsk` 0xFF000000 / 0x0F000000 / 0xF0000000: they take the expanding branch with `rtxP`
readers on the upper byte of CT32 memory) and the Z formats; none of them is a texture format a game draws with often.

## (c) Mipmap chains

`HashCacheKey::Create(TEX0, TEXA, clut, lod, region)`: the base level is always hashed; **if `lod` is not null**, the levels
`1 .. lod.y - lod.x` follow in the same hash, each from `GetTex0Layer(lod.x + i)`: the TBP0 and TBW of MIPTBP1 (levels 1-3:
`TBP1/TBW1` at bits 0/14, `TBP2/TBW2` at 20/34, `TBP3/TBW3` at 40/54) or MIPTBP2 (levels 4-6, same layout), the TW and TH
of the **context's TEX0 reduced by the absolute level** (not below 0), the format and the rest of it unchanged; the region
reduced by `AdjustForMipmap(i)` (shifted right, at least one texel). The header has `mipLevelTex0` and `textureHashMips`.

When is `lod` not null (`GSRendererHW.cpp`, around line 3393 and 3601)? When the draw uses mipmaps (`IsMipMapActive`:
TEX1.MXL > 0 and the mipmap not disabled by the game's state) **and** PCSX2's hardware mipmapping is on (`GSConfig.HWMipmap`,
the "Mipmapping" option in Graphics settings: the default is on in current builds) **or** trilinear filtering is forced. The
chain is hashed up to `mxl = min(TEX1.MXL, 6)`, whatever the levels this draw samples (`hash_lod_range = (lod.x, mxl)`);
`lod.x` itself comes from the draw (K, L, the vertices' LOD range), and the base TEX0 of the hash is the layer `lod.x`. So:

- a mipmapped texture has a different name with hardware mipmapping on and off (off: the base level alone, like a texture
  without a chain), and with it on, **the same texture can get several names** if two draws sample different first levels;
- the files for the levels themselves (`-mip1`, `-mip2`, ...) are dumped only with `DumpReplaceableMipmaps`, and replace
  the matching level of a chain; with no files for them PCSX2 generates the levels from the base replacement.

For the port: whether the game (MKSM) uses mipmaps at all is a Windows question (`PS2X_HD_PROBE` could count draws with
TEX1.MXL > 0, and which `lod.x` they use); if it does not, nothing of (c) matters.

## (d) Regions (`-r<W>x<H>`)

`SourceRegion::Create(TEX0, CLAMP)` (the CLAMP of the draw; for a mipmapped draw the `MIP_CLAMP` with MINU/MAXU/MINV/MAXV
shifted right by `lod.x`): along u, `WMS == 2` (region clamp) with `MAXU >= MINU` gives a region `[MINU, MAXU + 1)` if it is
smaller than `1 << TW` or reaches past it; `WMS == 3` (region repeat) with `MINU != 0` gives `[MAXU, (MINU | MAXU) + 1)`
(MINU is the mask, MAXU the fixed bits) under the condition `rw < w || (MAXU != 0 && rw <= w)` where
`rw = ((MINU | MAXU) - MAXU) + 1`; the same along v with WMT, MINV, MAXV and `1 << TH`. `Region::fromClamp` is that.

In the hash (`HashTextureLevel`): `tw`/`th` are the region's size when it has x/y, the rectangle is `GetRect`, and the branch is
the expanding one when `tw < bs.x || th < bs.y || fmsk != all || region.GetMaxX() > 0 || region.GetMinY() > 0`. So a region
**in y alone that starts at row 0** is still hashed as raw blocks (the block rows the region touches, `block_rect` aligned
outside), and any region with an x range, or one starting below row 0, as texels. The name: `region_width = GetWidth()`,
`region_height = GetHeight()` (0 for the axis without a region), written `"%llx-r%ux%u-%08x"` and with a palette
`"%llx-%llx-r%ux%u-%08x"` (`TEXTURE_FILENAME_REGION_*`): a name with `-r0x12-` is possible. The bits keep the TEX0's own
TW and TH. The older formats with the region as one hex number (`TEXTURE_FILENAME_OLD_REGION_*`: `-r%llx-`) are read by
`ParseReplacementName` too (task 25 has to accept them).

## Which PCSX2 setting changes the result

- **Hardware mipmapping** (`HWMipmap`) and forced trilinear: whether the chain is part of the hash (c). The one setting
  that matters most; the owner's pack was dumped with unknown settings, so a texture that is mipmapped in the game may or may
  not have names with the chain in them (if it does not match, try the base-level hash: `textureHash`).
- **Texture preloading / "paltex" (GPU palette conversion)**: the CLUT hash is made when `dump || replace || !paltex`, so
  with replacement loading on it is always there; nothing else changes the name.
- The clamp-region optimisation is not a setting (always on in master); a pack dumped by an older PCSX2 may have used the
  older name formats or lacked regions, **inferred**, from the `OLD_REGION` format strings.
- The **game's own state** decides the rest: TEXA, CLAMP, MXL and the MIPTBP registers at the draw.

## Left

- The names are still **unproven on the game**: `PS2X_HD_PROBE` on Windows (see `2026-12-11-hd-textures.md`).
- The probe must take TEXA, CLAMP, TEX1 and MIPTBP1/2 from the draw and snapshot the CLUT at its load; `paletteFull` needs
  `Texclut` (the TEXCLUT register) for CSM2 palettes. The probe in `gs_parallel_backend.cpp` still calls `textureHash` /
  `palette` without them (CT32, T8, T4 with CSM1 only), unchanged by this task.
- T8H, T4HL, T4HH and Z textures; the CSM1/CSM2 swizzled T4 path; stale CLUT slots (PCSX2's persistent `m_clut`).
