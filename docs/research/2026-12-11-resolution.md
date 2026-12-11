# A "Resolution" setting for the GPU GS backend (2026-12-11)

Read-only research: nothing was built or run. Line numbers are those of the patched working tree in `PS2Recomp/`
(patches up to 0081 applied) and of the paraLLEl-GS checkout `PS2Recomp/out/parallel-gs` (commit 3a66c19, a plain
clone made by `scripts/build.ps1:217-220`, never patched by this repository).

Goal: a sharper picture than 1x on paraLLEl-GS, always woven from the game's two fields like the 1x picture, and
stable from frame to frame. The current "progressive" option (`PS2X_GS_PROGRESSIVE=1` with `PS2X_GS_SSAA>=4`)
jitters and is to be replaced.

## 1. How the fields reach the weave today

- The game renders each field separately (SMODE2 INT=1, FFMD=1: "field rendering"), 640x224 in the NTSC mode (640x256
  in PAL), and draws every other field half a line lower in its own vertices (`docs/MKSM.md:413`). Its frame wait
  `0x274940` toggles its own field variable `0x4F5038` and polls CSR.FIELD (bit 13) until the two agree
  (`0x274A18-0x274A64`); when it is late (timer test at `0x2749E8-0x274A10`) it takes the path at `0x274A80`, toggles
  the variable without waiting, and the same display buffer stays on screen for another field.
- One scanout per field, on the EE thread at the start of the vertical blank: `ParallelBackend::VBlank`
  (`ps2xRuntime/src/lib/gs/gs_parallel_backend.cpp:535-632`). For field rendering at 1x it calls `gs.vsync()` with
  `skip_deinterlace = true` (`:587`), so paraLLEl-GS returns the raw merged field, `mode_width x mode_height` =
  640x224 (`gs_renderer.cpp:4339-4357`: `is_interlaced` stays true for FFMD=1, so the height is not doubled).
- The scanout image is copied to one of three host-visible buffers (`gs_parallel_backend.cpp:603-631`) with its
  sequence number, `parity = info.phase` (= `request.field`, CSR.FIELD at the vblank, `:572`, `:628`) and its DISPFB.
- `Present` (`:635-700`) hands the host thread the latest field and, when it is the field just before and has the same
  size, the previous one (`:649-656`, `:683-693`).
- `GS::latchHostPresentationFrame` (`gs_frontend.cpp:706-734`) runs `GsFieldBlend::apply` when
  `!frame.deinterlaced` and SMODE2 & 3 == 3. The weave (`gs_frontend.cpp:570-674`, header
  `include/runtime/gs/gs_field_blend.h`) handles any width and height: it interleaves the two fields into
  `2 * height` rows (field order from the parity, learned from the combing and swapped only after 8 decisive
  contrary votes, `:600-624`), blends each row 1-2-1 with its neighbours, and shows a buffer held for more than 12
  presentations on its own. If `2 * height` exceeds `kMaxPresentationRows` = 512 (`gs_frontend.cpp:708`) it falls back
  to the per-byte mean of the two fields at field height (`:631-643`). The host texture grows to any picture size up
  to 4096 (`ps2_runtime.cpp:549-560`).
- Super-sampling alone does not change the output size: the circuit is sampled at native size unless
  `high_resolution_scanout` (`gs_renderer.cpp:4643-4651`); without it `super_samples` stays 1
  (`gs_renderer.cpp:4318-4320`) and the scanout reads layer 0, the resolved (down-sampled) picture
  (`sample_circuit.frag`, end of `main`). The SSAA rates map to sample grids in `gs_interface.cpp:72-110`: X2 = 1x2, X4 = 2x2 (ordered), X8 = 2x4,
  X16 = 4x4 (x_log2, y_log2).

## 2. What paraLLEl-GS offers for a larger picture

### high_resolution_scanout

- Requires `force_progressive`, sampling rates x_log2 and y_log2 both non-zero (4 samples or more), no EXTWRITE and
  no forced deinterlace (`gs_renderer.cpp:4294-4310`); off in HDTV modes (`:4425-4427`).
- Each circuit is sampled at twice its width and height (`gs_renderer.cpp:4643-4651`, `4701-4709`): every output
  pixel is one position of the 2x2 sample quad (`sample_circuit.frag`: `single_sampled_coord = super_sampled_coord >> 1`,
  `quad_offset` from the low bits), the extra samples of 8x/16x averaged into it (`NUM_SSAA_SAMPLES = SUPER_SAMPLES / 4`).
  A pixel whose super-samples are not valid (last written single-sampled: a texture copy, a post effect) falls back to
  its single sample, i.e. a nearest-neighbour doubling of that pixel. The doubling is fixed: there is no 3x or 4x.
- The merged image is `mode_width << 1` by `mode_height << 1` (`gs_renderer.cpp:4849-4852`): for this game
  1280x448 per field, minus one row when field-aware (`:4854-4858`), so **1280x447 per field**. This is twice the
  field, which is the same number of rows as the woven 1x picture (640x448). The figure "1280x896" in
  `docs/MKSM.md:1352` and `docs/QOL.md:31` does not follow from the code (to be checked on a `PS2X_SHOT_DIR` PNG); a
  1280x896 picture would need four sample rows per field line and a scanout that reads them, i.e. a change inside
  paraLLEl-GS.
- **Field-aware rendering.** For field-rendered games (FFMD and INT, not progressive) high-resolution scanout turns on
  `render_pass.field_aware_rendering` (`gs_interface.cpp:4672-4682`), which the renderer applies to every following
  render pass that is not taller than 256 lines (`gs_renderer.cpp:1938-1946`): the sample rows are snapped to half a
  field line (`gs_renderer.cpp:2655-2659`, "snap single-sampled raster to half-texel"), the top-left tightening of the
  bounding box is skipped (`gs_interface.cpp:2539-2541`), and the demotions to single sampling for channel shuffles and
  Z feedback are skipped (`gs_interface.cpp:228-245`: "we essentially need to force super-sampling everywhere"). The
  result: the two sample rows of a field line fall on the frame's two lines, so each field at 2x is already a full
  448-line picture, and the next field (drawn half a field line lower) is the same picture moved by exactly one row.
- The scanout then aligns the two fields itself: when `info.phase == 0` the circuit is drawn one row higher
  (`vp.y -= 1.0f`, `gs_renderer.cpp:4925-4929`, `4958-4962`), and paraLLEl-GS's deinterlacer is not run
  (`should_deinterlace = !high_resolution_scanout && ...`, `:5103`). Each field is a progressive picture on its own.

### Why it jitters in this game

Today's progressive path (`gs_parallel_backend.cpp:582-587`) sets `skip_deinterlace = false`, so `slot.deinterlaced`
is true (`:627`) and the frontend weave is skipped (`gs_frontend.cpp:706`): every presented picture is one field,
aligned only by the one-row shift chosen from `info.phase = request.field` (`:572`). Any field whose real half-line
offset does not match that phase jumps:

1. a display buffer shown for two vblanks (the game was late, the `0x274A80` path; heavy rooms, loads) is scanned out
   once with phase 0 and once with phase 1: the same picture moves one row (half a frame line on the screen) and back;
2. after such a late frame the game's own field variable is toggled without the CSR.FIELD wait, so for a frame the
   drawn offset and the scanned phase can disagree, a two-row jump;
3. if the relation is inverted (the case `PS2X_GS_FIELD_PHASE=flip` was added for, `docs/MKSM.md:510`) every field
   alternates by two rows;
4. anything drawn at the same place in both fields (2D layers the game does not move by half a line, if any) is moved
   one row every other field by the shift itself, even with the right phase.

The 1x weave has none of this: it never moves a field, it pairs fields by display buffer (a buffer shown again is
not its own previous field), shows a held buffer alone, and learns the order from the picture with hysteresis.

### Other paths

- paraLLEl-GS's own deinterlacer (`fastmad_deinterlace`, `gs_renderer.cpp:5151-5195`, `weave.frag`): FastMAD, an
  adaptive weave/bob over four fields at field resolution; it is never run together with high-resolution scanout
  (`:5103`), and at 1x it is what `skip_deinterlace = false` gives. Not a route to 2x.
- `super_sampled_textures` (GSOptions, set off by `set_super_sampling_rate(rate, true, false)`,
  `gs_parallel_backend.cpp:372`): improves SSAA quality on texture-fed passes, does not change the output size.
- `adapt_to_internal_horizontal_resolution`, `raw_circuit_scanout`, `overscan`, `crtc_offsets`
  (`gs_interface.hpp:155-198`): framing options; `raw_circuit_scanout` is refused for interlaced output
  (`gs_renderer.cpp:4806-4809`). None upscales.

## 3. Design: Resolution 1x / 2x, woven

Idea: keep paraLLEl-GS's high-resolution, field-aware scanout, but (a) never let it shift a field (constant phase),
(b) hand the raw 2x fields to the frontend with their real parity, and (c) give the frontend each field's own rows
only (the even rows of the 2x field), so the unchanged `GsFieldBlend` weaves them exactly as at 1x.

Why (c) is the exact weave: field T's 2x row r is frame line r + c, field B's 2x row r is frame line r + c + 1 (one
row apart, field-aware). The woven picture takes each frame line from the field whose own line it is: even lines from
T's even rows, odd lines from B's even rows. So the 2x weave is the 1x weave applied to fields made of the even rows
of each 2x field: 1280x224 fields, woven into 1280x448 (under the 512-row limit; PAL: 1280x256 into 1280x512, still
inside it). Whether the even or the odd rows are the "own" rows does not matter: either choice gives a uniform grid,
and the weave's learned order decides which field goes on top. The picture no longer depends on `request.field`
being right for each buffer: a wrong parity shows as combing that the existing vote corrects, not as a jump, and a
repeated buffer is handled by the existing display-buffer pairing. The other half of the rows (each field's samples
of the other field's lines) is dropped; keeping them would be the "progressive" picture again.

What the user gets: 1280x448 woven (twice the horizontal resolution, vertical lines point-sampled at the exact frame
lines instead of box-filtered over a field line as 1x SSAA does, and anti-aliased by the 2x2 sample grid). The same
pixel count as the rejected progressive option, without its motion. A larger picture (1280x896, 3x, 4x) is not
available from paraLLEl-GS as it is: the scanout doubling is hard-coded (`gs_renderer.cpp:4643-4651`, `4849-4852`,
`sample_circuit.frag`), and the repository has no mechanism to patch the paraLLEl-GS clone. A true 2x vertical would
need 16x SSAA (four sample rows per field line) plus a paraLLEl-GS change to scan out 4x the field height; that is
a separate project.

### Settings

- New key `display.resolution` = `1` (default) or `2`, environment variable `PS2X_GS_RESOLUTION`, replacing
  `display.progressive` / `PS2X_GS_PROGRESSIVE` in `src/settings_ini.h:26`. `PS2X_GS_FIELD_PHASE` and the
  `MKSM_DEINTERLACE` / `display.deinterlace` option go (the weave is always on).
- SSAA needed: 2x needs 4 samples. Resolution 2 raises the effective rate to `max(display.supersampling, 4)`;
  8 or 16 add anti-aliasing on top of the 2x picture (the extra samples are averaged into each quad position).
- Cost: GPU, the 4x SSAA rendering (field-aware rendering keeps passes super-sampled that 1x SSAA demotes), measured
  at 60 fps in the first level with the progressive option (`docs/MKSM.md:1351-1354`, same GPU work); the sample
  memory is already sized for the largest rate (`dynamic_super_sampling`, `gs_parallel_backend.cpp:382-385`). CPU:
  readback 1280x447x4 = 2.3 MB a field instead of 0.57 MB; the copy into `frame.pixels` takes half of it (the even
  rows); the weave works on 1280x448 instead of 640x448, twice the 1x work (well under a millisecond, the loop is
  8 bytes at a time); the host texture upload doubles.

### Proposed patch `patches/0082-gs-woven-high-resolution.patch`

`ps2xRuntime/include/runtime/gs/gs_field_blend.h`, a GPU-free helper (testable in `ps2xTest`):

```cpp
    // MKSM: a field scanned out at twice the size by paraLLEl-GS's field-aware high-resolution scanout is already on
    // the frame's line grid, the next field one row lower: its own lines are its even rows. Keeping only those makes
    // it a field the weave above handles as at 1x (apply), at twice the width.
    static void takeOwnRows(std::vector<uint8_t> &out, const uint8_t *pixels, uint32_t width, uint32_t &height)
    {
        const size_t rowBytes = size_t(width) * 4u;
        const uint32_t rows = (height + 1u) / 2u;
        out.resize(rowBytes * rows);
        for (uint32_t row = 0; row < rows; ++row)
            std::memcpy(out.data() + row * rowBytes, pixels + size_t(row) * 2u * rowBytes, rowBytes);
        height = rows;
    }
```

(`#include <cstring>` added to the header.)

`ps2xRuntime/src/lib/gs/gs_parallel_backend.cpp`:

```diff
@@ PictureSettings (:192-221)
-        bool progressive = false;
-        bool flipPhase = false; // PS2X_GS_FIELD_PHASE=flip: ...
+        bool highResolution = false; // PS2X_GS_RESOLUTION=2: twice the size, the fields still woven by the frontend
 ...
-            if (const char *progressiveSetting = std::getenv("PS2X_GS_PROGRESSIVE"))
-                progressive = std::atoi(progressiveSetting) != 0;
-            if (const char *phase = std::getenv("PS2X_GS_FIELD_PHASE"))
-                flipPhase = std::string(phase) == "flip";
-            if (int(samples) < int(ParallelGS::SuperSampling::X4))
-                progressive = false; // high-resolution scanout needs 4 samples or more
+            if (const char *resolution = std::getenv("PS2X_GS_RESOLUTION"))
+                highResolution = std::atoi(resolution) >= 2;
+            if (highResolution && int(samples) < int(ParallelGS::SuperSampling::X4))
+                samples = ParallelGS::SuperSampling::X4; // high-resolution scanout needs 4 samples or more

@@ struct Picture (:231-240)
             bool deinterlaced = false;
+            bool ownRowsOnly = false; // MKSM: a field-aware 2x field: the frontend gets its even rows (takeOwnRows)

@@ SetPictureSettings (:366-376)
-        void SetPictureSettings(uint32_t samples, bool progressive) override
+        void SetPictureSettings(uint32_t samples, bool highResolution) override
         {
             std::lock_guard<std::recursive_mutex> lock(mutex);
-            const ParallelGS::SuperSampling rate = PictureSettings::samplesOf(int(samples));
+            const ParallelGS::SuperSampling rate =
+                PictureSettings::samplesOf(highResolution ? std::max(int(samples), 4) : int(samples));
             ...
-            settings.progressive = progressive && int(rate) >= int(ParallelGS::SuperSampling::X4);
+            settings.highResolution = highResolution;
         }

@@ VBlank (:571-587)
-            info.phase = request.field ^ (settings.flipPhase ? 1u : 0u);
+            const bool fieldRendered = !tallFrame && (request.smode2 & 3u) == 3u;
+            const bool highResolution = settings.highResolution && !tallFrame;
+            // MKSM: at 2x every field is scanned out at the same place: paraLLEl-GS moves a phase-0 field one row up
+            // (field-aware scanout, gs_renderer.cpp vp.y -= 1), which shook whenever the phase was not the buffer's
+            // own (a buffer held for two fields, the game's late frames); the frontend weave places the fields.
+            info.phase = highResolution && fieldRendered ? 1u : request.field;
 ...
-            const bool fieldRendered = !tallFrame && (request.smode2 & 3u) == 3u;
-            const bool progressive = settings.progressive && request.deinterlace && !tallFrame;
-            info.force_progressive = progressive || tallFrame;
-            info.high_resolution_scanout = progressive;
-            info.anti_blur = progressive;
-            info.skip_deinterlace = !progressive && !tallFrame && (fieldRendered || !request.deinterlace);
+            info.force_progressive = highResolution || tallFrame;
+            info.high_resolution_scanout = highResolution;
+            info.anti_blur = highResolution;
+            info.skip_deinterlace = fieldRendered; // raw fields for the frontend's weave, at 1x and at 2x

@@ after the copy (:627-628)
-            slot.deinterlaced = !info.skip_deinterlace;
-            slot.parity = info.phase;
+            // a progressive picture: paraLLEl-GS's deinterlacer ran, or a 2x scanout of a game that is not field rendered
+            slot.deinterlaced = !fieldRendered;
+            slot.ownRowsOnly = fieldRendered && scanout.high_resolution_scanout; // paraLLEl-GS may refuse it (EXTWRITE...)
+            slot.parity = request.field;

@@ Present (:674, :689)
-                frame.pixels.assign(mapped, mapped + size_t(slot.width) * slot.height * 4u);
+                uint32_t height = slot.height;
+                if (slot.ownRowsOnly)
+                    GsFieldBlend::takeOwnRows(frame.pixels, mapped, slot.width, height);
+                else
+                    frame.pixels.assign(mapped, mapped + size_t(slot.width) * slot.height * 4u);
 ...
-                frame.height = slot.height;
+                frame.height = height;
 ...
-                        frame.previousPixels.assign(previous, previous + size_t(before.width) * before.height * 4u);
+                        uint32_t previousHeight = before.height;
+                        if (before.ownRowsOnly)
+                            GsFieldBlend::takeOwnRows(frame.previousPixels, previous, before.width, previousHeight);
+                        else
+                            frame.previousPixels.assign(previous, previous + size_t(before.width) * before.height * 4u);
```

The pairing test at `:651-653` (same width and height) already keeps a 1x field from being woven with a 2x one after
a change of the setting; `GsFieldBlend::apply` resets on a size change (`gs_frontend.cpp:579-584`). Comment of
`PictureSettings` (`:186-191`) rewritten accordingly. `ParallelGS::ScanoutResult::high_resolution_scanout` is
`gs_renderer.hpp:37`.

Elsewhere (semantics only, the signature stays `(uint32_t samples, bool)`): `gs_backend.h:50`,
`gs_frontend.h:140`, `gs_frontend.cpp:1857` rename `progressive` to `highResolution`. In the repository:
`src/settings_ini.h:26` the new row
`{"display.resolution", "PS2X_GS_RESOLUTION", "1", "1 or 2: the picture's resolution; 2 is twice as wide and sharp (super-sampling 4 or more is used)"}`;
`src/mksm_overrides.cpp:5559-5562` reads `display.resolution == "2"`; the PC rows `:2700-2702`, `:2772` and the text
id `pc_progressive` (`:371`) become Resolution 1x/2x; `src/z_settings_menu.cpp:252-256`, `:299` likewise;
`launcher/src/main.cpp:315-323` a "Resolution" choice instead of "High resolution (progressive)". The removal of
`PS2X_GS_PROGRESSIVE`, `PS2X_GS_FIELD_PHASE` and `MKSM_DEINTERLACE` touches the same lines, `AGENTS.md` and
`docs/MKSM.md`.

Test (`ps2xTest/src/ps2_gs_tests.cpp`): `takeOwnRows` on a 2x5 picture keeps rows 0, 2, 4 and sets the height to 3;
and weaving two such fields with `GsFieldBlend::apply` gives the 2 * 3 row interleave.

## 4. Risks and how to verify

Risks:

- Field-aware rendering applies to every pass up to 256 lines tall and skips the single-sample demotion of channel
  shuffles and Z feedback (`gs_interface.cpp:228-245`): post effects (the screen effects seen in the save "void",
  `docs/MKSM.md:1345-1350`), shadows and bloom may show artifacts at 2x that 1x SSAA avoids.
- Passes finished by a texture copy lose the super-samples: those areas come out as 1x doubled horizontally (no worse
  than 1x).
- If the game's half-line offset were not exactly one 2x row (the game moving its fields by some other amount), the
  even-row weave would comb; the existing vote then settles on the least combing order, but static combing would stay.
- `has_complex_scanmsk_timeout` (`gs_interface.cpp:4641-4646`) turns `force_progressive` off and with it the 2x
  scanout for a while: the picture drops to 1x for those fields (the size change resets the weave for two fields).
- The HUD or 2D drawn at the same place in both fields shows as at 1x (each line twice), stable.

Verification (one game instance, no build beside it):

1. `PS2X_GS_RESOLUTION=2`, `PS2X_SHOT_DIR=<folder>`, `PS2X_SHOT_EVERY=0.5`: the PNGs must be 1280x448 in game (640x448
   at 1x); this also settles the "1280x896" note.
2. Stability: in a still scene (the pause menu over a level, a standing character), consecutive PNGs must be equal
   row for row; a vertical cross-correlation between shots must peak at a shift of 0 every time (the progressive option
   gave shifts of one or two rows). Repeat in a heavy room where frames are late (Forest Map 9), where the old option
   jumped most.
3. Weave order: no combing (alternating rows) on static horizontal edges; the `fieldCombing` measure of the woven
   rows should stay at the 1x level.
4. Sharpness: compare a crop of the same frame at 1x/SSAA 4 and 2x; edges of geometry and text at twice the
   horizontal detail, no nearest-neighbour stair-stepping on 3D edges.
5. Live switch from the F2 menu 1x <-> 2x <-> 2x with SSAA 16 while playing: no crash, the first woven picture after
   a switch within two fields; frame rate held at 60 (`MKSM_FRAME_INFO=1`).
6. Splash and loading screens (tallFrame, `gs_parallel_backend.cpp:546-565`) stay 640x448 progressive at both settings.
