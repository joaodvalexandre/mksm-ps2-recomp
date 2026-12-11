# HD texture packs: design study (2026-12-11)

Goal: load a PCSX2-format replacement pack (`Packs/replacements`, never committed), hash the game's textures the way
PCSX2 does, and show the HD image instead, with a Classic/HD toggle (`docs/QOL.md`, section 1, "HD textures on/off").
Read-only study: no code was changed or built, no game run.

Evidence marks: **[code]** read in the named file at the stated line; **[inferred]** concluded from the code but not
proved by a run; **[pack]** measured on the files in `Packs/replacements`. PCSX2 line numbers are from `master` at
commit `cf68d519363259a07ac114a8aecb4bf9080fcd50` (2026-12-11), files under `pcsx2/GS/` in github.com/PCSX2/pcsx2
(`R/HW/` below stands for `Renderers/HW/`). They drift: search by the function name.

## 1. PCSX2: names and hashes

### 1.1 File name

Parsed by `GSTextureReplacements::ParseReplacementName` (`R/HW/GSTextureReplacements.cpp` 198-266) with `sscanf`; the
formats are at lines 36-41 [code]. The name must end in `.` plus an extension; anything after the last field (such as
`-mip1`) makes the parse fail. Accepted shapes, tried in this order:

| Shape | Meaning |
|---|---|
| `<tex>-<clut>-r<W>x<H>-<bits>.png` | palette texture, region of W x H texels |
| `<tex>-r<W>x<H>-<bits>.png` | the same without palette (direct colour) |
| `<tex>-<clut>-r<hex64>-<bits>` and `<tex>-r<hex64>-<bits>` | old region encoding, converted to W x H |
| `<tex>-<clut>-<bits>.png` | palette texture, whole texture (W x H = `1<<TW`, `1<<TH`) |
| `<tex>-<bits>.png` | direct-colour texture, whole texture; CLUT hash is 0 |

`<tex>`, `<clut>` are lower-case hex without padding (`%PRIx64`), `<bits>` is `%08x`. The name never holds the
`TBP0`, `TBW` or the pixel data's address: a texture is found by its content only.

### 1.2 The three fields

1. **Texture hash** (`TEX0Hash`): XXH3-64 (seed 0, default secret, `XXH3_64bits_reset/update/digest`, so the same as a
   one-shot `XXH3_64bits` over the concatenated bytes) over the texture's pixel data as it sits in GS memory, see 1.3
   [code: `BlockHashState = XXH3_state_t`, `R/HW/GSTextureCache.cpp` 9251-9271].
2. **CLUT hash** (`CLUTHash`): XXH3-64 over the palette: 16 entries (T4) or 256 entries (T8) of 32 bits each, 64 or
   1024 bytes (`PaletteKeyHash`, `GSTextureCache.cpp` 8992-8999 [code]). The 32-bit entries are `m_mem.m_clut`
   (`GSTextureCache.cpp` 6785): the palette after the CLUT load, in index order, already expanded to RGBA8888 (a
   16-bit CLUT is expanded with TEXA) [inferred from `GSClut::operator const u32*` returning `m_buff32`,
   `GSClut.h` 127-130, and `Read32`, `GSClut.cpp` 364]. It is 0 when the format is not a palette format
   (`name.CLUTHash = name.HasPalette() ? hash.CLUTHash : 0`, `GSTextureReplacements.cpp` 172).
3. **Bits** (`TextureName::bits`, `GSTextureReplacements.cpp` 46-86, built in `CreateTextureName` 162-177 [code]):

| Bits | Field | Kept for |
|---|---|---|
| 0-5 | `TEX0.PSM` (6 bits) | every texture |
| 6-9 | `TEX0.TW` (log2 width) | every texture |
| 10-13 | `TEX0.TH` (log2 height) | every texture |
| 14 | unused (was TCC); cleared on load | - |
| 15-22 | `TEXA.TA0` | only direct-colour formats with `fmt > 0` (CT24, CT16, CT16S...) |
| 23 | `TEXA.AEM` | as TA0 |
| 24-31 | `TEXA.TA1` | as TA0 |

`HashCacheKey::Create` masks `TEX0` with `0x00000003FFF00000` (PSM, TW, TH only: not TBP0, TBW, CBP, CPSM, CSM, CSA,
CLD, TCC, TFX) and `TEXA` with `0x000000FF000080FF` (TA0, AEM, TA1) when `psm.pal == 0 && psm.fmt > 0`, else 0
(`GSTextureCache.cpp` 9404-9406 [code]). So CT32 and all palette formats have the TEXA bits 0. Note: the CLUT's own
format (CPSM) and TEXA enter a palette texture only through the hashed CLUT bytes.

Region fields: `region_width`, `region_height` are `u16`s of the `SourceRegion` (9409-9410). 0 means "whole TW x TH
texture". They are set for CLAMP region modes that cut the texture down, for "fixed TEX0" uploads larger than TW/TH,
and for a heuristic that shrinks the region to the size of a recent upload (`SourceRegion::Create`,
`GSTextureCache.cpp` 9201-9249; the upload heuristic at 6786-6820 [code]). Region textures hash only the region's
texels and have the `-rWxH` name part.

### 1.3 What bytes are hashed (`HashTextureLevel`, `GSTextureCache.cpp` 9273-9334 [code])

For the base level (and, when mipmaps are in use, the further levels, appended into the same running hash, 9418-9430):

- **Fast path**, no copy: when the texture is at least one block big, the format has no unused bits
  (`psm.fmsk == 0xFFFFFFFF`, which is every format except CT24, CT16/16S, the Z24/Z16 ones and T8H, T4HL, T4HH,
  `GSLocalMemory.cpp` 230-239) and there is no region offset: hash the **raw swizzled GS blocks**, 256 bytes each
  (`GS_BLOCK_SIZE`), in block-row-major order over the block rectangle of the texture (`off.bnMulti(...)`, block
  numbers of GS memory with the texture's `TBP0`/`TBW`/`PSM`). This applies to **CT32, T8 and T4**, i.e. all the
  game's pack textures. Block size in texels: T8 16x16, T4 32x16, CT32 8x8.
- **Expanded path** otherwise (texture smaller than a block in either direction, formats with unused bits, region not
  at the origin): unswizzle the block-aligned rectangle with `psm.rtx` (direct colour: 32-bit RGBA with TEXA applied)
  or `psm.rtxP` (palette formats: one index byte per texel), then hash row by row, `width * 4` or `width` bytes per
  row, dropping the block padding.

The hash is therefore a function of the GS-memory image (data **and** where the texture's pitch/offset puts it), not
of the PNG a modder sees. Two textures with the same pixels but another TBW (stride) hash differently on the fast
path only when the block grid differs; the block order is fixed by TBW, so a re-stride changes the hash [inferred].

### 1.4 When PCSX2 looks up and what it does on a miss

`GSTextureCache::LookupHashCache` (`GSTextureCache.cpp` 7173-7330 [code]): builds the key (CLUT supplied whenever
replacing, 7185), probes the hash cache with the full key, then (only when "paltex" is on) with the CLUT hash removed;
on a miss it calls `GSTextureReplacements::LookupReplacementTexture` (`GSTextureReplacements.cpp` 547-597), an exact
match of `TextureName` in an `unordered_map` built from the directory scan at start (`ReloadReplacementMap`, 395-). There is no
fallback that ignores the bits, the region or the CLUT; the one-hash names are keys with `CLUTHash == 0` and so only
match non-palette textures, and `s_replacement_textures_without_clut_hash` is only used to switch off the indexed
(paltex) path when some palette variant has a replacement (7229-7243). Replacement images are used as sampled
textures of any size: PCSX2's shaders use normalised coordinates, so size does not matter. Mip levels come only from
DDS files, via the loader (`LoadReplacementTexture`, 674-); the name scheme `-mipN.png` is used only for dumping
(`GetDumpFilename`, 301-330). Dumps store the texture as `psm.rtx` produces it (palette applied) [code, 885-920].

### 1.5 The pack in `Packs/replacements` decoded **[pack]**

2886 PNG files, all RGBA, all four times the logical size (every texture 4x: 4 x 4 for all 2885 whole-texture files,
and 2564 x 804 for the region file). Types: 1592 T8 + palette, 1293 T4 + palette (1 of them with a region), 1 CT32
without palette. Alpha uses the GS range (maximum 128 = opaque in 47 of 60 sampled files; the others are lower or
slightly above, e.g. 145 or 170, from filtering): the images keep PCSX2's raw GS alpha, the same convention as the
paraLLEl-GS texture image [inferred, see 2.4].

| File | tex hash | CLUT hash | bits | PSM | TW,TH | Logical size | PNG size |
|---|---|---|---|---|---|---|---|
| `1057799f073a653b-81654b014d87c68a-00002653` | 1057799f073a653b | 81654b014d87c68a | 0x2653 | 0x13 = T8 | 9,9 | 512 x 512 | 2048 x 2048 |
| `107d8ec722bcb614-7e1685e20a3045df-00001dd3` | 107d8ec722bcb614 | 7e1685e20a3045df | 0x1dd3 | T8 | 7,7 | 128 x 128 | 512 x 512 |
| `10ddf5023e310230-cbba39c259715323-00001994` | 10ddf5023e310230 | cbba39c259715323 | 0x1994 | 0x14 = T4 | 6,6 | 64 x 64 | 256 x 256 |
| `111b89a9728a28e9-b00415e30201c955-00001993` | 111b89a9728a28e9 | b00415e30201c955 | 0x1993 | T8 | 6,6 | 64 x 64 | 256 x 256 |
| `9f11a50d23392b3-00002a80` | 09f11a50d23392b3 | (none, CT32) | 0x2a80 | 0 = CT32 | 10,10 | 1024 x 1024 | 4096 x 4096 |
| `b0533312bc9afd02-aa96aed0cd5ca2ce-r641x201-00001994` | b0533312bc9afd02 | aa96aed0cd5ca2ce | 0x1994 | T4 | 6,6 | region 641 x 201 | 2564 x 804 |

Decoding: PSM = bits & 63; TW = (bits >> 6) & 15; TH = (bits >> 10) & 15; every `bits` in the pack has bits 14-31 zero
(none is a CT24/CT16 texture), the smallest texture is 8 x 16. The region file is "fixed TEX0": its region (641 x 201)
is larger than its 64 x 64 TW/TH (the PCSX2 `IsFixedTEX0` case); one file of 2886, so skipped in a first version.
Consequence: this pack is almost purely palette textures **with** the CLUT in the name, so the CLUT hash is not
optional here: the same pixels with another palette are another file.

## 2. paraLLEl-GS and this port

Pinned at `3a66c1976170cbc2cb53a3593fabbc7c4b2ccfbd` (`PS2Recomp/ps2xRuntime/cmake/ParallelGS.cmake`, from
`patches/0026-parallel-gs-backend.patch` line ~35 [code]); the checkout is `PS2Recomp/out/parallel-gs`, and the
build already rewrites one of its files at configure time by string replacement
(`ParallelGSTransferTails.cmake`, patch 0026 lines 79-108 [code]): a precedent for patching it.

### 2.1 How it samples

There is a host-image texture cache, not a plain VRAM sampler [code]:

- VRAM is a Vulkan buffer in native GS layout (`buffers.gpu`, plus `buffers.cpu`, a separate host copy on discrete GPUs
  and the same buffer on UMA: `gs/gs_renderer.cpp` 370-398). It is the **only** copy: the GS VRAM is not mirrored in
  the runtime (the runtime's backend only forwards, `ps2xRuntime/src/lib/gs/gs_parallel_backend.cpp` 415-421, 436-445).
- For each draw with `TME`, `GSInterface::drawing_kick_update_texture` (`gs/gs_interface.cpp`, to line ~1800) builds a
  `TextureDescriptor` (TEX0, TEX1, TEXA, CLAMP, MIPTBP, `palette_bank` = the CLUT instance, `samples`;
  `gs/gs_renderer.hpp` 87-120), computes its effective rectangle (`compute_effective_texture_rect`,
  `gs_renderer.cpp` 1274-1305: the part of the texture that can be reached under the clamp mode, possibly cut down),
  and hashes the descriptor (1612-1620). It looks in the render pass's map, then in the page tracker
  (`tracker.find_cached_texture`, 1701), and on a miss calls `renderer.create_cached_texture(desc)` (1709).
- `GSRenderer::create_cached_texture` (`gs_renderer.cpp` 1356-1435) makes a **RGBA8 `VkImage`** of the rectangle's size
  (`immutable_2d_image(width, height, R8G8B8A8_UNORM)`, 1378-1385; pooled in a slab, `pull_image_handle_from_slab`
  1371, `recycle_image_handle` 1306), and queues a `TextureUpload`. The image is filled later in
  `flush_cache_upload` -> `upload_texture` (`gs_renderer.cpp` 3523-3640): the compute shader `shaders/upload.comp`
  reads VRAM (or a CPU scratch copy of one page, `promote_cached_texture_upload_cpu` 1488-1511), unswizzles, **applies
  the CLUT** from `buffers.clut` (instance `palette_bank`, `CSA`), TEXA, and the REGION_REPEAT mask (`umsk/vmsk`),
  and stores RGBA8. So: yes, palette-expanded host-image copies exist, one per (descriptor, CLUT instance).
- The cached image stays valid across render passes until the page tracker sees a write to its pages
  (`tracker.register_cached_texture`, 1725-1735, `gs/page_tracker.cpp` ~486-498).
- The sample is taken in `shaders/ubershader.comp` 1050-1260: the coordinate is computed in **logical texels**
  (`uv * size.xy` for perspective, `scale_1`), clamped in texels against `region` (`texture_clamp`, 947-952),
  snapped to 1/16 texel (1203-1209) and only then multiplied by `inv_scale = size.zw` plus `bias`, giving a normalised
  coordinate for `textureLod` on a `sampler2D` of the bound image (nearest or linear sampler, 1225-1227).
  `size`, `region`, `bias` come from the host: `TextureInfo.info` in `gs_interface.cpp` 1768-1794, where
  `sizes.xy = (1<<TW, 1<<TH)` but `sizes.zw = 1 / view_width, 1 / view_height` **of the image view**, and
  `region.z/w = view_width - 1` for CLAMP.

### 2.2 Consequence: substitution needs no shader change (probably)

Because the shader works in logical texel units and only the last multiplication uses the image's own size, a 4x image
can be bound if the host sets `sizes.zw = 1 / logical size`, the CLAMP region from the logical size, `bias = 0`, and
the image is the whole texture. Then the existing path samples the HD image: the 1/16 snap stays on the logical
grid, so an HD texel is picked with 16 sub-positions per logical texel; nearest sampling gives crisp HD texels,
linear (`mag_linear`) filters in HD space. **[inferred]**, to be shown by the experiment in 3 (step 4).
Texture modes that need care [code/inferred]:

| Case | Why | Treatment |
|---|---|---|
| REGION_REPEAT (`WMS/WMT == 3`) | applied while the image is built (`umsk/ufix` in `upload_texture`, 3545-3560), not in the sampler | do not substitute; PCSX2 handles it by region names. Later: build region replacements |
| REGION_CLAMP | shader clamps in texels against `region` (1771-1790); the effective rect may be cropped, with `bias = -rect.x / w` (1796-1797) | substitute only when the rect is the whole texture (`rect.x == y == 0`, size 1<<TW x 1<<TH), else skip |
| plain REPEAT | handled by the sampler address mode on normalised coordinates | works unchanged |
| render target used as texture | the image comes from the RT path / shadow copies, not from uploads; the data was never in the host transfers | never matches a pack name (PCSX2 does not replace them either); decided by the "was the data written only by host transfers" test, see 2.3 |
| mipmaps (`rect.levels > 1`) | the pack's PNGs have no mip chain | skip; mipmapped textures keep the original (MKSM probably barely uses them: to be counted) |
| SSAA textures (`desc.samples > 1`, layers) | arrayed image path (1161-1210) | `super_sampled_textures` is off in this port (`gs.set_super_sampling_rate(rate, true, false)`, `gs_parallel_backend.cpp` 342-346 area) [inferred]; skip if on |
| CLUT changes | texture image is keyed by `palette_bank` | a new CLUT instance is a new descriptor: the hash is recomputed for it |

### 2.3 Where to hash: the VRAM data is not on the CPU

The CPU does not hold the pixel data in a usable form: host-to-local transfers are either written into `buffers.cpu`
immediately (single-page, hazard-free case, `gs_interface.cpp` 3020-3125) or queued as a payload and copied to the GPU
by a shader (`transfer_state.host_to_local_payload`, 3013-3016); `buffers.cpu` may not hold them, and the CLUT is
processed on the GPU into 16-bit lanes (`shaders/clut_write.comp`, `buffers.clut`). Options:

| Option | Idea | For | Against |
|---|---|---|---|
| A. CPU shadow VRAM in the runtime backend | `ProcessGIF`/`UploadImage` already walk every transfer (`observeGIF/observeImage/observeRegister`, `gs_parallel_backend.cpp` 255-330); additionally decode BITBLTBUF/TRXPOS (DSAX/DSAY, DPSM, DBP, DBW; today ignored) and swizzle the IMAGE data into a 4 MiB shadow in native layout; also emulate LOCAL->LOCAL copies if needed | hashing never waits for the GPU; independent of paraLLEl-GS internals; texture assets (uploaded by IMAGE transfers) are exactly what a pack replaces; a texture rendered into never matches because its blocks are not from transfers (mark pages written by draws or copies as dirty) | duplicates a swizzle (the runtime has `ps2_gs_memory.h`, `ps2_gs_psmt8.h`, `ps2_gs_psmt4.h`, `ps2_gs_psmct32.h` for the CPU backend: reuse); CPU cost of every upload; local copies and draw-to-VRAM missed (flag them) |
| B. read the real VRAM on a miss | `gs.map_vram_read` (`gs_interface.cpp` 4240-4260) syncs and returns host-visible VRAM | exact, simple; also what the first experiment uses | `flush + wait` stalls the GPU for every new texture: unusable at 60 fps except as a diagnostic |
| C. hash on the GPU | shader XXH3 | no stall | XXH3 in compute is large work, plus a readback to compare with the pack; no |

Recommendation: A for production, B for the first experiment. The palette: derive the CLUT from the same shadow at
the moment of a TEX0 write with CLD, following `GSClut::Read32` (CSM1 swizzled read of CBP with CPSM CT32/CT16, CSA
offset, expansion of a 16-bit CLUT with TEXA), and keep per CLUT instance the 16 or 256 entries and their XXH3
hash; the instance number that paraLLEl-GS uses (`render_pass.clut_instance`, `gs_interface.cpp` 745-785) is only
known inside paraLLEl-GS, so the hook has to be there (2.5) or the backend must track its own palette (TEX0 CBP/CSA +
the VRAM generation). Palette-load code of the CPU backend to copy from: `gs_cpu_backend.cpp` 558-640 [code].

### 2.4 Where to substitute

- The texture object is created at `gs_interface.cpp` 1707-1745 (miss path of `find_cached_texture`) and consumed at
  1768-1800 (`TextureInfo`: `view`, `sizes`, `region`, `bias`). That is the natural hook: a small upstream-style
  interface, e.g. `struct TextureReplacer { virtual bool replace(const TextureDescriptor &, ReplacementView &out) = 0; }`
  set through `GSInterface`, called once per newly created cache entry (`create_cached_texture` returns the image;
  remember `image->get_cookie()` -> replacement, erased or set on **every** creation, so a pooled image reused by
  another texture never keeps a stale replacement), and consulted when `TextureInfo` is filled. A replaced entry
  fills `info.view` with the HD image's view, `sizes.zw` with 1 / logical size, `region` and `bias` from the logical
  size, and `TEX_INFO_LONG_TERM_REFERENCE` as before. The original image is still created and uploaded (the page
  tracker needs it for invalidation); optional later: skip the upload for replaced ones.
- HD images: `Vulkan::ImageCreateInfo::immutable_2d_image(w, h, R8G8B8A8_UNORM)` with initial data, pooled by the
  backend, loaded asynchronously by a worker thread (PNG decode of a 2048x2048 image is tens of ms) with the original
  shown until ready (PCSX2's async path does the same, `GSTextureReplacements.cpp` 568-577). Memory: 2886 files at 4x
  is large (a 512 x 512 T8 becomes 2048 x 2048 x 4 = 16 MiB): cache by use with an LRU budget, not preload.
  PNG decoding is available in the tree (Granite's `third_party/stb`, `Granite/vulkan/texture/texture_files.cpp`
  uses it) or raylib's stb; XXH3 is not in the tree and has to be added (xxhash.h, BSD) [code: grep, no match].
- The "Classic" setting is then: no replacer installed, or the replacer returns false. The toggle can be live
  (existing live-settings mechanism, `patches/0077-gs-live-picture-settings.patch`): flip a flag, then invalidate
  the texture caches (`tracker.invalidate_texture_cache`) so descriptors are re-evaluated.
- Threading: the backend runs on its own GS thread under a recursive mutex (`gs_parallel_backend.cpp` 225-249,
  `patches/0047`), so the replacer is called on the GS thread: file I/O and decoding go to a worker thread.

## 3. Plan, risks, first experiment

### 3.1 Steps (rough days of work, one person, without the game-side visual tuning)

| # | Step | Days |
|---|---|---|
| 1 | **Probe**: no substitution; hash and log matches against the pack's names (3.3) | 1.5-2 |
| 2 | Shadow VRAM + CLUT tracker in the backend (A above), tested by unit tests against hand-built blocks; hash identical to step 1's | 3 |
| 3 | Pack index: scan folder/zip, parse names (copy of the 1.1 formats, ~60 lines), `tools/` check script listing names the game never hits | 1 |
| 4 | Hook patch in paraLLEl-GS (descriptor + view + sizes) with a stub that substitutes one fixed image, to prove 2.2 visually; the patch against the pinned tag via the `ParallelGSTransferTails`-style rewrite or a `PATCH_COMMAND` | 2 |
| 5 | Real replacer: async PNG load, LRU of HD images, skip rules of 2.2, `[mksm-hd]` counters | 3 |
| 6 | Settings: Classic/HD row in the PC rows, F2 overlay, `settings.ini`, pack detection (folder or zip in the project), live toggle with cache invalidation | 2 |
| 7 | Region textures (`-rWxH`), CT16/CT24 names (TEXA bits), "fixed TEX0" regions | 2-3 |
| 8 | Tuning: filtering of HD textures, alpha, memory budget, load hitches at 60 fps (the project's full-speed rule), docs and tests | 3 |

Total about 17-20 days; a visible first result after step 4 (about 8 days).

### 3.2 Risks

- **Hash exactness** (high): PCSX2's hash depends on GS memory layout, TBW, the block padding rules and, for the
  region and the "upload size" heuristic, on emulator-specific logic (`GSTextureCache.cpp` 6786-6820). Expect some
  names never to match; the probe measures the share before any investment.
- **VRAM shadow fidelity** (medium): textures written by draws or by LOCAL->LOCAL copies, partially overwritten
  textures, VRAM aliasing (a texture uploaded, then overdrawn, then used); a "never from host transfers" flag per page
  avoids wrong matches, not missed ones.
- **CLUT** (medium): the CLUT hash needs PCSX2's exact `m_clut` content (CSM1/CSM2, CSA, CPSM, TEXA for 16-bit
  CLUTs, and for T4 the 16 entries chosen by CSA). A mistake loses every palette texture, which is nearly the whole pack.
- **Hot-path cost** (medium): hashing on every cache miss; memoise by (TBP0, TBW, PSM, TW, TH, region, VRAM write
  generation of its pages, CLUT instance generation).
- **paraLLEl-GS internals** (medium): the cache keys, slab reuse of `VkImage`s, hazards of long-term references and
  the potential-feedback paths (`gs_interface.cpp` 1440-1470, 1590-1640) assume one image per descriptor: do the
  substitution after all of it, in `TextureInfo`, and never touch the page-tracker registration.
- **Maintenance** (low-medium): a patch on the pinned paraLLEl-GS tag (a second kind of patch besides `patches/`; as
  `ParallelGSTransferTails.cmake`, a failed string match is a hard error at configure time, which is wanted).
- **Memory and loading hitches** (medium): 4x textures, 16-64 MiB each for the big ones; async load with the original
  shown meanwhile will pop; PCSX2 has the same behaviour (`LoadTextureReplacementsAsync`).
- **Pack licence and data** (process): the pack is third-party; it stays out of the repository (`Packs/` is git-ignored),
  its author must be credited in the README as with the other third-party work.

### 3.3 First experiment (feasibility, no substitution, no patch to paraLLEl-GS)

Goal: show that PCSX2-compatible hashes of the game's textures can be reproduced, and measure how many of the pack's
2886 names the game's first minutes produce.

1. In `gs_parallel_backend.cpp` (diagnostic only, `MKSM_HD_PROBE=1`, tag `[mksm-hd]`, removed or kept as documented
   diagnostic per `AGENTS.md`): in `observeRegister` track TEX0_1/TEX0_2 (0x06/0x07), TEXA (0x3b), CLAMP and TEXCLUT.
   On a TEX0 write (a superset of the real uses), `Flush()` + `gs.map_vram_read(0, 4 MiB)` (B above; slow, the game
   runs far under 60 fps, announce it) and compute: the TEX0 hash by 1.3 (fast path only, T8/T4/CT32, texture at least
   one block, no region), the CLUT hash by `Read32` (CSM1 only: CT32 and CT16 CLUT, T8 and T4), the bits field by 1.2.
2. Add `xxhash.h` to the probe and the name builder `%llx-%llx-%08x`; load the file names of `Packs/replacements`
   (a set) once.
3. Log per unique (hash triple) whether the full name matches, whether only the texture hash and bits match (a CLUT
   mistake), and whether neither (hash or layout mistake); print counts every 10 s. Dump the bytes of the first
   few mismatches for comparison with a PCSX2 run on the same texture (PCSX2 can dump with `DumpReplaceableTextures`,
   names directly comparable; `D:\Games\Emulators\pcsx2` is on this machine).
4. Read the result: a high share of full matches proves the hash, the shadow-free read, the CLUT; a high share of
   texture-only matches isolates the CLUT code; none at all points to the block order or the raw-vs-expanded rule
   (1.3) first. Run it on the title screen, the character select and one level; the pack was dumped from the same
   game (region PAL/NTSC to be confirmed: the disc is PAL `SLES-53524`; a pack from another region may not match at
   all, which the probe shows in minutes).

Pass criterion: at least a few hundred full matches in a level, with zero false matches (every full match has the
pack image of the matching logical size 4x). Cost: 1.5-2 days (the CLUT read is the longest part).
