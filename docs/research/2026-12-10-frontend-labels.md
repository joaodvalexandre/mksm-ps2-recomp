# Front-end label pictures (static analysis, 2026-12-10)

Static analysis of the PAL ELF (`SLES_535.24`) only: nothing was run or built. **Verified** means read in the
disassembly; **inferred** means deduced and not checked. Addresses are EE addresses. Follows
[2026-12-10-options-menu.md](2026-12-10-options-menu.md) (sections 2, 4 and 7 there). Goal: hide each label picture
of the front-end clips and draw the same words with the game's font, so that text packs translate the menus.

## Summary

- Every front-end clip is drawn by one chain: render slot 5 `0x377EB8` -> `0x373DD0` (one frame of the clip) ->
  `0x373BA8` (one display element) -> **`0x22F510` (one shape = one bitmap, a list of textured triangles)**, which
  writes the GIF packet straight into the game's packet buffer (write pointer at `0x65E600`). There is no
  intermediate queue as on the Xbox; `0x22F510` is the PS2 equivalent of OpenShao's per-graphic record range.
- A shape's bitmap is identified by the clip's own **"CRC" section**: library `player+0x2E8`, 16-byte entries,
  entry `bitmapId + 4`, CRC at `+0xC` (the texture slot at `+8`). The same CRC is the key of the game's texture cache
  (`0x755330`). This is the same layout OpenShao reads on the Xbox (`scene+0x2E8`, `entry+8` slot, `entry+12` key).
  Most stable key: **that CRC** (one per language for the localized clips).
- A wrapper of `0x22F510` can skip a shape (set `$t0 = 0`: the function returns at once) and compute its screen
  rectangle and fade from its arguments and two globals (`0x4F45D0` matrix, `0x4F45E8` colour transform).
  Entry `0x22F510`, end `0x22FF50`, first word `0x27BDFF00`; called only from `0x373D84`.
- Six clips are localized (picture labels): main menu, character select, arena select, Load Game, Options, Kontent.
- The main-menu words exist in the text table (1436-1440 at least, from the old text-engine table 0x4B14E0); the
  Audio page and Brightness words exist as the pause options' ids 1427-1431, 1492. A full template comes from
  `MKSM_TEXT_EXPORT`.

## 1. Call path and the per-shape draw (verified)

```
0x377EB8 (screen render, slot 5)        a0 = screen; player = *(screen+8)
  0x374D90(player)                       player+0xC = 1
  0x373DD0(player, a1, &2.0f, &alphaOverride(0), t0=0, t1=0, t2=1)
    fits the clip stage to the screen (player+0x2B4 scale X, +0x2C4 scale Y, +0x2BC/+0x2C8 offsets;
    640 = *(0x4F500C) wide, 480 or 512 lines by the PAL flag 0x4E5CAC)
    0x230510(...)                        scissor/viewport (not read)
    frame = player+0x2B0 + player[0x33C]*8 = {s32 elementCount, s32 firstElement}
    for each element i: 0x373BA8(player, firstElement + i, &alphaOverride)       call at 0x3740E0
      element = player[0x2AC] + index*0xF0
      0x230D90(element+4, player+0x2B4)  matrix 0x4F45D0 = element matrix x stage fit
      0x230E90(element+0x1C)             colour transform 0x4F45E8 = element's
      for each s < element[0x4C]: shape = player[0x2A4][element[0x50+4s]] (if index < player[0x2D0])
        slot = 0x3757A0(player[0x2E8], shape[8] + 4)        texture slot of the bitmap, -1 = none
        if slot >= 0 and player[0x338] and !player[4]:      per-draw upload (dynamic VRAM)
          tex->vt+0x3C = 0x26DA28(mgr, slot); tex->vt+0x24 = 0x26B800(mgr, slot, 0, 0)  (sceDmaSend)
        blend = element name "a0" -> 1, "s0" -> 2, else 0   (strcmp 0x474F28 with 0x592920 / 0x592928)
        0x22F510(...)                                         call at 0x373D84, returns to 0x373D8C
```

**`0x22F510` draws one shape** (0x22F510-0x22FF50):

| arg | value | meaning |
|---|---|---|
| `$a0` | `shape+0x24` | vertices: `3*n` x `{s32 x, s32 y}` in twips (1/20 pixel, Flash units) |
| `$a1` | `shape+4` | 4 bytes R, G, B, A (byte 3 replaced by the override byte if that is non-zero; 0 here) |
| `$a2` | slot | texture slot in the texture manager `*(0x4F0164)` (-1: untextured) |
| `$a3` | `shape+0xC` | UV matrix, 6 floats: `s = m0*x + m1*y + m2`, `t = m3*x + m4*y + m5` |
| `$t0` | `shape[0]` | triangle count `n` (`<= 0`: returns at once, branch at 0x22F560) |
| `$f12` | `player+0x334` | depth (x 2^32 into XYZ2.Z) |
| `$t1` | `player+0x338` | 0: scale UVs by the texture size (`+0x168/+0x16A` of the slot record) |
| `$t2` | `player+0x344` | blend mode (ALPHA_1 0x44 normal, 0x48 for "a0", 0x42 for "s0") |

Shape record (`*(player+0x2A4)[i]`): `+0` triangle count, `+4` RGBA, `+8` **bitmap id**, `+0xC` UV matrix (0x18),
`+0x24` vertices. Element record (0xF0 bytes): `+0` short name ("a0"/"s0" select the blend), `+4` 2x3 matrix,
`+0x1C` colour transform (8 floats), `+0x4C` shape count, `+0x50` shape indices (s32). The clip frames are baked:
each frame lists its own element records (no tree walk at draw time).

Inside `0x22F510`: the colour is transformed per channel, `c' = clamp(c*mul + add, 0, 255)` with
`{mulR, addR, mulG, addG, mulB, addB, mulA, addA}` at `0x4F45E8` (0x22F568-0x22F6F4); a GIF tag (template 0x585398
textured, 0x5853A8 untextured), TEX0 from the slot record `+0x230` (TFX forced to MODULATE, TCC 1), ALPHA_1 and
TEST registers, then per vertex `ST` (textured only), `RGBAQ`, `XYZ2`. Position (0x22FD68-0x22FE2C):

```
X = m0*x + m1*y + m2,  Y = m3*x + m4*y + m5          m = 6 floats at 0x4F45D0
GS x (12.4) = int(X*16/20 - 20) + 0x6C00
GS y (12.4) = int(Y*16/20 - 20)/2 + (0x7880 NTSC | 0x7800 PAL) + *(0x67BA58+0x34)   (field offset)
```

So in frame pixels of the 640x480 (NTSC; 640x512 PAL) canvas: `px = X/20 - 1.25`, `py = Y/20 - 1.25` (the field
drawing halves y). The same chain draws every Flash clip: `0x373DD0` is also called by the background layers
(0x129A7C-0x12A2EC, clips loaded by 0x1287D0: "castle", "option bg", "kontent bg", "main bg", ...) and by the dialog
and loading animations (0x378498, 0x378638); `0x373BA8` and `0x22F510` have a single caller each (verified by a
scan of every `jal` in the ELF; the other "references" are data words at 0x52A658 and 0x4F497C).

## 2. Bitmap identity and pixels

Verified, from the loader `ProcessLoadedFlashData` 0x373548 (the asset is a container read by 0x212728 count /
0x212738 `(pkg, i, &ptr, &size)`):

| sub-file | reader | content |
|---|---|---|
| 0 | 0x374848 ("ANI", Anim2DInit) | frames / elements |
| 1 | 0x374610 ("CRC", version "10") | 4-byte CRC per bitmap, copied to `entry[4..count-1]+0xC` (only when `player+4 == 0`) |
| 2 | 0x374760 (Objects2DInit) | objects |
| 3 | 0x373968 ("SHP", Shapes2DInit) | shapes |
| 4.. | loop at 0x373728 | bitmaps: `entry+0` data pointer, `+4` size |

The library `player+0x2E8`: `+8` entry count, `+0xC` entries of 16 bytes `{data ptr, size, texture slot, CRC}`.
`0x3757A0(lib, i)` returns `entry[i]+8` for `4 <= i < count`, else -1. For each bitmap in load mode 0 (the mode of
every front-end screen: 0x377DC0 passes 0), the loader looks the CRC up in the texture cache `0x755330`
(`0x375868(cache, crc, &slot)`); on a miss it creates the texture `0x25EF58(pool, data, 3, 0)` and inserts it
(`0x375920(cache, crc, slot)`). Modes 1 and 2 create and upload at once (`vt+0x24` = 0x26B800). Texture slots: records
of 0x430 bytes at `*(*(0x4F0164)+0x20)`, at most 321 (`0x26D848`); the manager's interface `*(0x4F0160)` =
`*(0x4F0164)+4`, vtable 0x585D38. The pixels are the bitmap sub-file of the clip asset; they reach VRAM by
`0x26B800` (DMA, `sceDmaSend` at 0x26BA70), at an address picked by the VRAM pool given to the player (mode 0:
`*(0x4E53B8)`; inferred to be "FRONTEND_VRAM" / "Menu Dynamic VRAM", 0x581550 / 0x581538).

Keys, from most to least stable:

1. **CRC of the clip's CRC section** (`entry[bitmapId+4]+0xC`): fixed by the asset, independent of VRAM placement,
   slot number and load order; it is already the game's own identity for a bitmap (texture cache key). The
   localized clips are separate assets per language, so a label has one CRC per language (OpenShao's Xbox table
   has 4-5 CRCs per label for the same reason). Inferred: the PS2 CRCs may equal the Xbox ones if they were computed
   on the source art; not checked, log them (see section 3) rather than copy.
2. `(clip asset id, bitmap id)`: `shape+8` (= `*(a3-4)` inside `0x22F510`) with the clip id `*(res+4)` (table in
   section 4). Stable per asset, readable without the CRC section.
3. Texture slot, VRAM address or a pixel hash: unstable (slots and VRAM depend on load order and the cache) or costly.

## 3. Hooking (verified unless marked)

Hook **`0x22F510`**: `{start 0x0022F510, end 0x0022FF50, first word 0x27BDFF00}`. In the `Before` part of the port's
`hookedCall` wrapper, at entry:

- caller check: `$ra == 0x00373D8C` (always true today);
- player: **`$s0`** (0x373BA8 keeps the player in `$s0` and has not restored it at the call); element: `$s2`;
- shape: `$a3 - 0xC`; bitmap id: `read32($a3 - 4)`; CRC: `lib = read32($s0+0x2E8)`,
  `read32(read32(lib+0xC) + (id+4)*16 + 0xC)` with `4 <= id+4 < read32(lib+8)`;
- **skip** (a): write 0 to `$t0`; the original then returns at 0x22F560 without writing any GIF data (the texture
  was already bound by the caller; harmless);
- **rectangle** (b): for the `3*$t0` vertices at `$a0`, apply the 6 floats at `0x4F45D0` (already the element matrix
  times the stage fit, set by 0x230D90 just before), take the bounding box, divide by 20: frame pixels on the
  640x480 canvas (640x512 when 0x4E5CAC is set). The matrix can scale or skew (zoom-in transitions), so use the box;
- **fade** (b): `A = clamp(rgba[3]*mulA + addA, 0, 255)` with `rgba = $a1`, `mulA = f32(0x4F4600)`,
  `addA = f32(0x4F4604)`. Inferred: the label's own alpha is constant, so `fade = A / rgba[3]` and the text alpha is
  `round(0x7F * fade)` on the font's 0..0x7F scale (the Options overlay uses 0x7F selected, 0x50 others). Check the
  first shape's RGBA with one log line (0x80 or 0xFF).

Drawing the text: `0x2F5778(x, y, alpha, align, char *text, f12 scaleX, f13 scaleY)` does not draw at once; it queues
the string in a font instance (0x37F930 -> 0x37E878: up to 0x7F strings, 0x3F00 bytes of text) that is drawn later
in the frame (inferred: after the clips, since the Options values drawn by slot 7 *before* the clip appear on top).
So it can be called from the `Before` of `0x22F510` itself or, simpler, from the `After` of `0x377EB8`
(`{0x00377EB8, 0x00377F80, 0x27BDFFC0}`) using rectangles collected during that call - same frame, same fade.
`callGameFunction` in `mksm_overrides.cpp` passes integer arguments only: the call needs `$f12/$f13` set as well.
Text y: the font takes frame coordinates like the clip (inferred from the Options overlay: values at x 0x1A5 sit
beside the clip's row pictures; NTSC y 0x12A, PAL 0x13E).

Hooking `0x373BA8` instead (`{0x00373BA8, 0x00373DD0, 0x27BDFF50}`, args `(player, elementIndex, &override)`)
gives one call per element, but skipping a single shape there means re-implementing its loop; `0x22F510` is the
right granularity. A first diagnostic (`MKSM_TRACE_LABELS=1`, say) that logs, per new `(clip id, bitmap id, CRC)`,
the box and RGBA from this hook builds the PS2 label table in one pass through the menus in each language.

## 4. Front-end screens and their clips

Animation resources: 0x288-byte objects from 0x5C45E0 (pointer table 0x4AEE30, 4 bytes each). English clip ids
from the constructor 0x12D5A0, other languages from 0x12AE70 (disc set `*(0x4E5C08)` via 0x1E7120; the port orders
the sets en, fr, it, de, es, so 1-4 are inferred to be fr, it, de, es). Screen objects from the static constructors
0x139A30, 0x12F9D0, 0x130F70, 0x13E940 (verified: vtable stores and `0x377DC0(this, resource, ...)` in each enter
slot; screen roles from the main-menu switches at 0x1358C8-0x135BF4 and the screens' own switches).

| screen object | vtable | enter / update | resource (table slot) | clip en / 1 / 2 / 3 / 4 | role |
|---|---|---|---|---|---|
| 0x5CA578 | 0x573AF8 | 0x13A350 / 0x135528 | 0x5C6950 ([9]) | 0x58 / 0x59 / 0x5A / 0x5B / 0x5C | main menu (verified) |
| 0x5CC8F0 | 0x573C78 | 0x13EDD8 / 0x13CCD0 | 0x5C6BD8 ([10]) | 0x5E / 0x5F / 0x60 / 0x61 / 0x62 | main rows 0-2 go here, it goes to 0x5CC9A0: character select (inferred) |
| 0x5CC9A0 | 0x573C30 | 0x13EF58 / 0x13E200 | 0x5C6E60 ([11]) | 0x63 / 0x64 / 0x65 / 0x66 / 0x67 | back goes to 0x5CC8F0: arena (level) select (inferred) |
| 0x5CA388 | 0x5735C0 | 0x12FC90 / 0x12F728 | 0x5C70E8 ([12]) | 0x72 / 0x73 / 0x74 / 0x75 / 0x76 | Load Game (verified; main row 3, port's delete-save hooks) |
| 0x5CA5B8 | 0x573AB0 | 0x13A408 / 0x136560 | 0x5C7370 ([13]) | 0x68 / 0x69 / 0x6A / 0x6B / 0x6C | Options with Audio and Gameplay pages (verified) |
| 0x5CA608 | 0x573A68 | 0x1376D8 / 0x1382E8 | 0x5C75F8 ([14]) | 0x6D (0x7B if PAL flag) / 0x6E / 0x6F / 0x7A / 0x71 | Kontent (verified) |
| 0x5CA410 | 0x573B40 | 0x13A320 / 0x134818 | 0x5C7880 ([15]) | 0x57 (all) | brightness = PAL Video Config |
| 0x5CA3C8 | 0x573768 | 0x131108 / 0x1306B0 | 0x5C45E0 ([1]) | 0x5D (all) | dialog host (save prompt, delete dialog) |

Only those six resources get per-language ids, so only those six clips can hold translated label pictures
(verified: a scan of every reference to the resource objects finds `+4` written only by 0x12D5A0 and 0x12AE70).
The non-localized clips (brightness 0x57, dialog 0x5D, and resources 1-13 and 21-28: 0x40, 0x77, 0x4F, 0x78, 0x42,
0x41, 0x44, 0x45, 0x43, 0x46, 0x50, 0x51, 0x53, 0xA1, 0x55, 0x56, 0x35, 0x52, 0x54, 0x55, 0x56; among them the
background layers loaded by 0x1287D0) may still contain English-only words (inferred: the brightness page title, if any); the trace in
section 3 will show them. Kontent's sub-screens (Kredits, movies, concept art, arenas, photos; `fe_Gallery.cpp`)
are pages of the Kontent clip and the gallery code, not separate screens. Inferred from OpenShao's Xbox table, the
picture labels to expect: main (Single Player, Koop, Versus, Load Game, Options, Kontent), Options (title,
Brightness/Video, Controller, Audio, Gameplay), Audio (title, Music, Effects, Speech, mode), Gameplay (title,
Rounds, Time, Camera), Kontent (title and its entries), character select, arena select and Load Game titles; and
on the Xbox some transition bitmaps (main -> Options, main -> Kontent) bake the labels in, which the PS2 likely
shares.

## 5. Strings in the text table

- No exported template is in the repository (`Packs/lang/test.txt` is a 5-entry glyph test); the port writes one
  with `MKSM_TEXT_EXPORT=<absolute file>`. The WAD text is not stored as plain ASCII (searched: no match), so the
  strings could not be read statically.
- Known ids (verified as table data or port code, words from `test.txt` and the port):
  - main menu: the old text-engine row table 0x4B14E0 lists 1436-1443; 1436 Single Player, 1437 Koop,
    1438 Load Game (port), 1439 Options, 1440 Kontent (the Options/Kontent rows share the empty handler 0x141A50);
    1441-1443 unknown (Versus is a candidate). A second old table at 0x4B14A8 lists 1604-1608, then 1603 (unknown;
    possibly the Kontent entries).
  - Audio page and Brightness: pause option rows 0x4C7EF0 = 1427 Music Volume, 1428 Sound Effects, 1429 Speech
    Volume, 1430 Audio Output, 1431 Brightness, 1492 Camera Control.
  - Never fetched by code but present: 1468-1478 (Video Config rows), On/Off 1481/1482 (options note).
- Still to find in the export: Video/Audio/Gameplay Config, Rounds, Match Time, the screen titles, Kontent entries.
  Missing ones become port strings (appended ids, already translatable by packs).

## Next steps

1. A trace hook on 0x22F510 (section 3) to log `(clip id, bitmap id, CRC, box, RGBA)` per new bitmap, one pass per
   language; one `MKSM_TEXT_EXPORT` to map each label to a text id.
2. Then the replacement: skip listed CRCs, queue the text at the box with the fade (font scale fitted to the box
   height, alignment from the label's side).
