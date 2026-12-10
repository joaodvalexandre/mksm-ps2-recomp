# Widescreen: keeping the 2D at 4:3 (2026-12-10)

Static analysis of the PAL ELF (`tools/ee_disasm.py`, the generated code); nothing was built or run. Each fact is
marked **verified** (read in the code) or **inferred** (deduced, to check with a run, a trace or a GS dump).

Goal: on a wider picture, every screen-space 2D element keeps its 4:3 shape: `x' = a x + b` with `a = k =
f32(0x4F4E08)` = (4/3)/aspect (0.75 at 16:9), widths times k. The Flash clips are done (shape hook / matrix
`0x4F45D0`, twips; `wideAnchor` in `src/mksm_overrides.cpp` picks centre or edge anchoring per box).

## 0. Summary: four hook points cover everything found

| what | hook | first word | end (next function) | coordinates at the hook |
|---|---|---|---|---|
| all font text (menus, pause menu rows, hint row with its button glyphs, HUD text, dialogs, "LOADING", "Press START") | `0x37E4B8` (per-string glyph packer) | `0x27BDFED0` | `0x37E878` | `$a1` = glyph vertex array, `$a3` = glyph count; 4 vertices of 0x30 bytes per glyph, x = float at +0, y at +4, frame pixels of the 640-wide screen |
| sprite objects (pause panel frame, HUD pieces, loading screen pieces, other atlas sprites) | `0x265F50` (one object -> GIF) | `0x27BDFF20` | `0x266B10` | after the call: the last 12 qwords of the packet (`$a0`: u32 base, u32 qword count) are 4 vertices `[ST, RGBAQ, XYZ2]`; x = s32 word 0 of XYZ2, GS 12.4 fixed, screen centre 2048.0 (32768) |
| filled rectangles (panel borders without a sprite, UI bars) | `0x24BC60(x0, y0, x1, y1, u8 *rgba, flag)` | `0x44842000` | `0x24BF60` | `$a0` = x0, `$a2` = x1, integers, frame pixels of 640 |
| message-box rectangles | `0x2FA260(x0, y0, x1, y1, u8 *rgba, flag)` | `0x27BDFFA0` | `0x2FA428` | `$a0` = x0, `$a2` = x1, integers, frame pixels of 640 |

All four are screen-space by construction (no projection in their x: verified), so particles and other projected 2D
never reach them. The open risk is screen-space 2D placed *from* a projection (a marker over an enemy, if the game
has one): it would be squeezed twice. A one-line trace per hook (box, caller `$ra`) during a level settles it.

## 1. Font text

**Queue** (verified). Every public entry ends in `0x37E878(fontInstance, desc)`:

- `0x2F5778(x, y, alpha, align, text, f12 scaleX, f13 scaleY)`: per line, `left = x - (int)(width(line) * scaleX) / 2`
  with `width = 0x2F5F90(line, align)`, so **x is always the centre of each line** (verified: no left/right mode in
  this entry). `align` picks the font instance, not the alignment: `align & 2` -> `0x6CC350` (also in the width
  measure), `align & 4` -> `0x6D4A40` (line step 48), else `0x6DD130`. `alpha < 0` is
  `-RGBA` (a colour). It calls `0x37F930(inst, rgba, text, mode 0, f12 left, f13 y, f14 scaleX, f15 scaleY)`.
- `0x37F930`: mode 0 queues the whole text at `left`; mode 1 centres each line (`x - w/2`), mode 2 right-aligns it
  (`x - w`). Callers: 0x2F5188, 0x2F5778, 0x2F5B68, 0x2F6638, 0x2F8F98.
- `0x37F8B8(inst, rgba, text, flags, f12 x, f13 y, f14..f17 clip box, f18 scaleX, f19 scaleY)`: callers 0x2F62C8,
  0x2F6638, 0x37F810. `0x37E408` is a fourth wrapper (only caller 0x37DFC8, the instance init).
- Queue entry (0x60 bytes at `inst + 0x10 + i * 0x60`, count at `inst+0`, up to 0x7F; text copied into the
  instance at `inst + 0x2FB0`, so the caller's pointer is not kept): `+0` x float (left edge after alignment),
  `+4` y, `+0x30` RGBA bytes, `+0x34` text, `+0x38` flags (bit 0 normal draw, bit 1 the other path), `+0x3C`
  scaleX, `+0x40` scaleY, `+0x44 / +0x48 / +0x4C / +0x50` clip box x0, y0, x1, y1 in frame pixels (0x37F930 puts
  0, 0, `*(0x4F500C)`, `*(0x4F5010)`, the whole screen).

**Draw** (verified). The frame renderer `0x2416A0` calls `0x2F6D58` (at 0x241C6C), which draws instances
`*(0x512D58)` = 0x6CC350 and `*(0x512D60)` = 0x6DD130 with `0x37EA18(inst)`; `0x2F6DD0` clears them afterwards.
`0x37EA18` copies each entry to its stack (`0x37FCF8(dst, inst, i)`, its only caller), sets SCISSOR_1 from the
entry's clip box, then `0x37FC80(inst, entry)` -> `0x37EC80` (flag 1) or `0x37EF68` (flag 2). `0x37EC80` puts the
entry's scaleX into the instance's `+0x6EF0` when it is not 1.0, lays out the glyph quads (`0x37F138`), and
`0x37E4B8(inst, glyphs, 0, count, flags)` converts them to GIF and sends them at once (`sceDmaSend`, channel 2):
`x_gs = (x * W / 640 + 2048 - W / 2) * 16`, `W = *(0x4F500C)`. `0x37EF68` also ends in `0x37E4B8`. Who draws the
third instance 0x6D4A40 was not found (inferred: elsewhere, or not used in the cases seen).

**Best hook: `0x37E4B8` entry** (before the conversion): the whole string's glyph quads in frame pixels, in a
temporary buffer, so it can be changed in place. Glyph g, vertex v: `float *x = a1 + g * 0xC0 + v * 0x30`;
a glyph with a non-zero word at `+0x28` of its first vertex is skipped by the game (0x37EC80 clears them all
before the call, so all are drawn there). The box of the string = min/max of those x; `wideAnchor(left, right)`
gives `a, b`; write `x = a x + b`. This handles every entry point, alignment, scale and multi-line text, and the
hint row's button symbols, which are glyphs of the font (`=` Cross, `~` Triangle, `*` Square, `|` Circle, `{}` `]`
`$` `^` others: `docs/TRANSLATING.md`; that the hint row is font text is inferred).

Caveats:
- The scissor was set from the unchanged clip box. Text moved by `wideAnchor` stays inside a full-screen box;
  a narrow clip box (a scrolling window, if any) could cut it (inferred, none identified).
- A shadow string (the pause rows draw the same text at +2, +2 first) is a separate string: with `wideAnchor`'s
  thresholds both get the same anchor unless the box straddles a threshold; plain centre squeezing has no such risk.
- **The port's own font text** (`fontText` / `drawLabelText`, `installFontLabels`) already applies `wideAnchor`
  itself (`scale * anchor.first`, `centre`): with the global hook it must pass `{1, 0}` instead, or it is squeezed
  twice. Its strings live in the `g_labelText` slots, but the pointer is lost at the queue (copied into the instance),
  so telling them apart at `0x37E4B8` would need a mark (for example a flag bit in the entry `+0x38`, or a
  host-side flag set around the port's own `kFontDraw` calls and checked at the queue `0x37E878`).
- Alternative hook without the width: replace `0x37FCF8` (leaf, first word `0x24020060`, end `0x37FD40`;
  `$a0` dst, `$a1` inst, `$a2` index: copies 0x60 bytes from `inst + 0x10 + i * 0x60`) and transform the copy's
  x, scaleX (`(entry == 1.0 ? f32(inst + 0x6EF0) : entry) * k`) and clip x0/x1, before the scissor is computed.

## 2. Sprite objects: the pause panel, the HUD pieces, the loading screen

**Objects** (verified). Pool at 0x642AE8 (allocator `0x30F948`, clear-all `0x30FBE8`). Fields: `+0x78` flags,
`+0x98` rotation (radians from degrees), `+0xB0 / +0xB4` scale x, y (0 means 1), `+0xC0 / +0xC4` **screen x, y
floats in frame pixels of 640**, `+0x128` texture, `+0x13C..+0x142` RGBA shorts (`0x200EC0` sets RGB),
`+0x71` flip mode. `0x30FDD0(obj, set, sprite, resource)` fills the size and UVs from the atlas table
`*(0x5D2064)` (8 bytes a sprite: u0, v0, u1, v1) and the set table 0x4E1678 (12 bytes, `+8` -> `obj+0x128`).
Creators: 0x132208, 0x1822D8, 0x182A18, 0x185608, 0x1858F8, 0x18D898, 0x18DCC8, 0x192040, 0x193870, 0x196AA0,
0x1973D8, 0x197868, 0x19A700, 0x1D2268, 0x1D2288, 0x2B0590, 0x2B0D18, 0x2B11E0, 0x2DD3E0, 0x2F77C8, 0x2F7A50,
0x2F7F10, 0x2FAC28, 0x322F48, 0x323170, 0x36AB88, 0x36B680, 0x36B878.

**Renderer `0x265F50(ctx, obj, node+4, node+8)`** (verified). The only reader of `+0xC0/+0xC4` with the colour
shorts. Width `w = size * scaleX`, height likewise; anchor flags in `+0x78`: bit 1 `x -= w`, bit 3 `y -= h`,
bit 4 `x -= w/2`, bit 5 `y -= h/2`; bits 9-11 pick the Z. Corners (rotated by `+0x98` if non-zero) then
`X = ((obj.x + vx) * W / 640 + 2048 - W / 2) * 16` plus a per-vertex short offset, written as 4 vertices of
3 qwords `[ST, RGBAQ, XYZ2]` (x = s32 word 0 of XYZ2) at the end of the packet; the new qword count is stored in
`ctx+4` at the very end (single epilogue at 0x266AC8). Called from `0x266B10` (collects the visible nodes of a list,
sorts them with qsort comparator 0x267F78, opens a VIF1 DIRECT block: the "VIF1 DIRECT GIF data from the EE"; its
callers 0x2401F0 <- 0x24C510, and 0x24AB50) and from `0x266FD0` (one layer, sent with `sceDmaSend`; called by the
frame renderer 0x2416A0 at 0x241CE8, after the font flush).

**Hook**: before, save `n0 = u32(ctx+4)`; after, if `u32(ctx+4) - n0 >= 12`, the 4 vertices' XYZ2 are at
`base + (n - 12 + 3i + 2) * 16`, i = 0..3 (`base = u32(ctx+0)`). Take the box in frame pixels
`px = (X / 16 - 2048 + W / 2) * 640 / W`, `wideAnchor`, and write back `X = ((a px + b) * W / 640 + 2048 - W/2) * 16`
(around the centre this is `X' = 32768 + (X - 32768) * k`). Exact also for rotated sprites. Simpler but inexact
for rotation: in the before hook set `obj.x = a x + b` and `obj.scaleX = (scaleX ? scaleX : 1) * k` (`+0xB0`;
the anchor flags then stay consistent since `w` includes the scale), restore both after.

Who uses it:
- **Pause menu panel** (verified for the code path, inferred for the picture): `0x1981A8` (menu list) calls
  `0x192040(menu, sprite, x0, x1, y0, y1, ...)`, a framed panel of sprite objects (corner and edge pieces from the
  atlas, `obj.x = x0 + 5` etc., flags 0x30 = centred); with sprite -1 it draws the four borders as rectangles with
  `0x24BC60` instead (section 3). `0x19A700` places further sprite objects (resource 0x600B2) at `(x, y)`.
  The rows are font text (`0x198EE0` -> 0x2F6A90; `0x1988D8` -> 0x2F5B68 / 0x2F6638, shadow at +2).
- **Loading screen** (inferred): the module of `LoadScreenLoad.cpp` (`ProcessLoadingScreen` = 0x2FB108,
  around 0x2FAA70-0x2FB538): `0x2FAC28` creates a sprite object (its own copy of 0x30FDD0), `0x2FB348` draws
  text with 0x2F53A0 (font) and renders frames with 0x2416A0. Note: the loading frames are 512x448 "tall frames"
  (docs/MKSM.md, patch 0026); both converters use `W = *(0x4F500C)` and the centre 2048, so squeezing around the
  GS centre stays right whatever W is.
- **HUD** (inferred, to verify): the health orb, name bar and EXP pieces from the HUD atlas are most likely sprite
  objects (the only EE path found that turns atlas sprites into VIF1 DIRECT GIF data); the EXP and name text is
  font. A bar that shrinks is either a sprite with `scaleX` or a 0x24BC60 rectangle: both are covered. If the orb
  is a model drawn through VU1 instead, it follows the 3D view and needs nothing.

HUD anchoring: HUD pieces near the screen edges get edge anchoring from `wideAnchor` (x' = kx on the left,
`kx + W(1-k)` on the right), which keeps them at the 4:3 edge distance; positions were not read statically (the
creators take them from data); the trace above gives them.

## 3. Rectangles and boxes in pixels

- `0x24BC60(x0, y0, x1, y1, u8 *rgba, flag)` (verified): integer frame pixels; builds a 6-vertex fan around the
  centre (floats, stride 0x10) and draws it with `0x22DC98` (`X = ((int)x + 0x6C0) * 16`, i.e. 1728 = 2048 - 320
  fixed for W = 640; `Y = ((int)y / 2 + 0x788) * 16`). Callers: 0x192040 (panel borders), 0x196AA0, 0x1973D8,
  0x197868, 0x199ED8 (in-level menus). Hook at entry: change `$a0`, `$a2`.
- `0x2FA260(x0, y0, x1, y1, u8 *rgba, flag)` (verified): two triangles through `0x22DF80` (same fixed offsets),
  after `0x230510(0, 0, 640, 224|256)` (SCISSOR_1). Reached through `0x2FAA70` from `0x2F8F98`, a message box
  that also queues its text with 0x37F930 and sets the font's scale (0x37F800). Callers of 0x2F8F98: 0x216B70,
  0x2171E0, 0x217508, 0x2C5C18, 0x2C6148, 0x2F9808. Hook at entry: `$a0`, `$a2`.
- Full-screen fades and backgrounds must stay full width: `wideAnchor` already leaves boxes of 75 % of the width
  or more unchanged.
- `0x22D7D0` (same fixed offsets) has no direct caller (inferred: called through a pointer; not examined).

## 4. Not covered / to check

- The title screen's "Press START button" and the loading screen's "LOADING": inferred to be font text (covered
  by section 1); not traced to the exact call.
- Screen-space 2D positioned from a projection (markers over characters), if any: squeezed twice by these hooks.
- Front-end paths already handled by the clip hooks (shape hook, `0x230D90`) do not use these four functions
  (verified for 0x22F510 / 0x22FF50, which have their own emitter 0x22EB10).

## 5. The front end's No/Yes dialog box (screen 0x5CA3C8), follow-up

Question: the box (dark blue fill, ornate gold frame, about 512 of 640 px wide, centred) stays stretched with all
the hooks above in place.

**How the dialog screen draws** (verified):
- Vtable 0x573768 (pairs of (offset, function), 8 bytes each): +0x0C 0x130FE0, +0x14 0x131000, +0x1C 0x131108
  (enter: `0x377DC0(this, resource 0x5C45E0, ...)`, the clip player at `this+8`), +0x24 0x1306B0 (input), +0x2C
  **0x377EB8 (render, the generic one)**, +0x34 0x131618 (title text only: one `0x2F5778`), +0x3C 0x377BF8
  (empty, `jr ra`).
- `0x377EB8(this, a1)`: calls the +0x3C slot (empty here), then, if `this+8` (player) is set,
  `0x373DD0(player, a1, &2.0f, &0, 0, 0, 1)`, then `0x375D58(this+0xC)` (the option list: No / Yes, font).
- `0x131148(dialog)` builds the dialog: `0x377F80(this, &1)` (animation state 1 of clip 0x5D), the option list
  with `0x3771B8(this, ..., x 0x140 = 320, y 0xCD = 205, ...)` and a text item with `0x376F40` (text 0x59E). Neither
  draws a box: 0x3771B8 / 0x376F40 only create font text entries (drawn by 0x375D58).
- `0x373DD0` (the clip player draw) sets SCISSOR (0x230510), then for each element `0x373BA8`, which draws each
  shape with `0x22F510` (return address 0x373D8C) after `0x230D90` sets the matrix. Its only other emitter,
  `0x22FF50(player+0x304, player+0x300, 2, 1)` (a two-triangle solid shape, the player's background), runs only when
  the last argument is 0; `0x377EB8` passes 1, so it is skipped for screens.
- Every caller of `0x373DD0` (0x377EB8, 0x1299E0, 0x378440, 0x3785D8) goes through `0x373BA8` -> `0x22F510`; no
  other path from the dialog screen emits geometry. So, statically, **the box can only be clip 0x5D's shapes,
  drawn by 0x22F510** (inferred from the absence of any other emitter; the clip data itself was not parsed).
- The boot message box `0x2F8F98` (autosave notice, "Checking save data") has the same look and is a different
  thing: through `0x2FAA70` -> `0x2FA260` it draws a **full-screen dim rectangle** `(0, 0, W, 480)` (PAL:
  `(0, -40, W, 512)`), colour (0, 0, 0, 0x45), then highlight rectangles for its options; its ornate box also comes
  from the dialog clip drawn by the screen manager. The 0x2FA260 hook sees that dim rectangle as full width,
  correctly left alone.

**Why it stays stretched** (inferred, to confirm with one log line):
1. `wideAnchor` leaves any box of `>= 0.75 * W` unchanged as a background. The dialog box is about 512 / 640 = 0.80
   of the width, so it is classed as a background and stretched. A rule such as "background only if it reaches
   both edges (left <= 0.02 W and right >= 0.98 W)", or a threshold of 0.9, keeps real backgrounds and squeezes the
   box (centred, by the 8 % centre rule).
2. With `wideElementAnchor` the box is per element: if clip 0x5D's element that holds the box also holds a
   full-screen shape (a dim layer under the box, as the boot box has), the element's box is the whole screen and
   every shape in it is left stretched. Then the rule needs to be per shape for shapes that are themselves under
   the background threshold, or the full-screen shape excluded from the element's box.
3. If the trace that found no 0x22F510 calls logs only new `(clip, bitmap, CRC)` triples (`MKSM_TRACE_LABELS`),
   the box's shapes would not show: solid fills have no bitmap, and bitmaps seen before are not logged again. A
   trace of every 0x22F510 call while the dialog is open (element `$s2`, box from the matrix and the vertices,
   `wideAnchor` result) settles 1-3.

Hook point: the existing shape hook (`0x22F510`, first word `0x27BDFF00`, end `0x22FF50`) is the right one;
nothing else needs hooking for this box.
