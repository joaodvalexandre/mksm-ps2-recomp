# The Options menus (static analysis, 2026-12-10)

Static analysis of the PAL ELF (`SLES_535.24`) only: nothing was run or built. **Verified** means read in the
disassembly; **inferred** means deduced and not checked. Addresses are EE addresses. Text ids are decimal unless
written in hex (`0x5BB` = 1467).

## Summary

- MKSM has **two** options menus, built by two different engines:
  1. **Front end** (main menu row 4, "Options"): C++ screen objects (`fe_MainOptionKotentMenu.cpp`, string at
     0x573970) that drive a pre-authored Flash-like animation (`Paradox/Flash/AnimMenuGUI.cpp`, `AnimMenuMan.cpp`,
     strings at 0x592970/0x5929C0). The row labels are **pictures in that animation**; the code has no row table, it
     only moves a cursor, requests animation states (frame ranges) and draws the **values** with the font at fixed
     coordinates.
  2. **Pause menu** (Select in a level, entry "Options" text 421, handler 0x1AA900): the generic text-menu engine
     (manager 0x5D20E0) with a **data row table** `{u32 text id, u32 handler}` at 0x4C7EF0 (6 rows: Music Volume,
     Sound Effects, Speech Volume, Audio Output, Brightness, Camera Control), labels drawn with the **font**, row
     count taken from the table terminator, values drawn by a per-menu draw callback, input by an event callback.
     This is the easy place for native PC rows.
- The PAL front-end Options page has **three** entries (Video, Audio, Gameplay Config; cursor 0..2, verified).
  **Video Config on PAL is only the brightness calibration screen** (one slider). There are no Contrast, Widescreen,
  Progressive or Position rows in the code: text ids 1468-1478 and On/Off 1481/1482 are never fetched by code
  (verified over all 310 calls of the text fetch 0x1E7158: no immediate, no computed id, no table entry). The
  widescreen setter 0x2268B0 has no caller (its only "references" are DWARF records at 0x4F3870), so nothing in
  either menu reaches 0x4F4E08. Progressive has no code at all.
- The Options animation still holds frames for two pages the PAL code never shows (pages 4 and 5, below) and a fourth
  highlight state on the top page that the code skips: very likely the NTSC game's Controller Config row and Video
  Config page left in the data (inferred; one screenshot test settles it, see the hook plan).

## 1. How the menus are reached (verified)

- **Front end**: the main menu screen 0x5CA578 (update 0x135528) confirms with a 6-way jump table at 0x5738A0 on its
  cursor (`this+0x34`): row 4 (0x135B30) requests its animation state 0xF and switches to the Options screen
  0x5CA5B8 (`0x377FD8(this, 0x5CA5B8, 2)`, then `0x377F80(0x5CA5B8, {0})`, cursor reset); row 5 (0x135BB8) opens
  Kontent 0x5CA608. The `{text id, handler}` table at 0x4B14E0 with the empty handler 0x141A50 for Options/Kontent
  belongs to an old "FE Menu" descriptor (0x4B1528) of the generic text engine, not to the PAL front end.
- **In game**: the pause table 0x4C72C8 is Continue (0x1A4, 0x1AA9C0), **Options (0x1A5, 0x1AA900)**, Exit Game
  (0x1A7, 0x1AA9D8). 0x1AA900 copies the saved settings 0x5C3F80 to the working copy 0x5CA850 (0x660 bytes,
  0x210058) and sets the pause manager's sub-menu (`0x5D20E0+0x6B4 = 1`, `+0x6C = 1`), which shows the
  "Game Options" container 0x4C8118 (referenced at 0x1AB4AC) whose list is the descriptor 0x4C7F28 ("Option List").

## 2. Front-end screen framework (verified)

Base class: constructor 0x377C60, base vtable 0x592A50. Each screen object holds its vtable pointer at +0x38; GCC 2.x
vtables, 8-byte entries `{s16 delta, s16, u32 pfn}`.

| slot (pfn offset) | base | meaning |
|---|---|---|
| 1 (+0x0C) | 0x377CF0 | destructor |
| 2 (+0x14) | 0x377D50 | reset |
| 3 (+0x1C) | pure | enter: `0x377DC0(this, animResource, 1, 0)` creates the animation player at `this+8` |
| 4 (+0x24) | pure | per-frame update `(this, u32 *padRepeat, u32 *padPressed)`: input, some drawing |
| 5 (+0x2C) | 0x377EB8 | render: calls slot 7, then renders the animation player |
| 6 (+0x34) | nop | per-frame extra |
| 7 (+0x3C) | nop | overlay draw (value texts) |

Global screens, built by the static constructor 0x139A30:

| object | vtable | slots 3 / 4 / 6 / 7 | what |
|---|---|---|---|
| 0x5CA3C8 | | | dialog host: "Save option settings?" (0x131540: dialog 0x3771B8 + text item 0x5C0 via 0x376F40) |
| 0x5CA410 | 0x573B40 | 0x13A320 / 0x134818 / nop / nop | brightness screen = PAL "Video Config" |
| 0x5CA578 | 0x573AF8 | 0x13A350 / 0x135528 / 0x1352E8 / nop | main menu |
| 0x5CA5B8 | 0x573AB0 | 0x13A408 / **0x136560** / 0x13A460 / **0x135F88** | **Options** (top, Audio and Gameplay pages) |
| 0x5CA608 | 0x573A68 | 0x1376D8 / 0x1382E8 / 0x137810 / 0x137B48 | Kontent |

Pad words: Up 0x1000, Right 0x2000, Down 0x4000, Left 0x8000, Triangle 0x10, Cross 0x40, Square 0x80, Start 0x800.
Up/Down/Left/Right are read from the repeat word (`*a1`), Cross/Triangle/Square from the pressed word (`*a2`).
Sounds: `*(0x52AD00)()` move, `*(0x52ACF8)()` accept, `*(0x52ACFC)()` back.

### The animation player and its states (verified)

- Animation resources: 0x288-byte objects 0x5C45E0.. (pointer array 0x4AEE30/0x4AEE40). Layout: +0 state count,
  +4 **clip asset id**, then up to **40** states of 16 bytes at +8: `{+0 index, +4 first frame-1, +8 last frame-1,
  +0xC page}` (0x3742A0 appends one: `(res, &first, &last, &page)`).
- The clip id is per language: 0x12AE70 sets `+4` for languages 1-4 (0x1E7120 = language 0..4); for Options
  (0x5C7370) 0x69/0x6A/0x6B/0x6C, for the next clip 0x5C75F8 0x6E/0x6F/0x7A/0x71 and 0x7B for English when
  0x4E5CAC is set. English comes from another initialiser (not found). So the label pictures are **localized,
  inside the clip asset**. The brightness screen's clip is 0x5C7880 (`*(0x4AEE6C)`; its three states are its pages
  0x11/0x12/0x13).
- The clip is loaded through the asset queue 0x379350 (queue at 0x755DB8; `0x3731C0` passes `res+4`, callback
  0x373548). Inferred: the id is an entry of the game data archive (`GAMEDATA.WAD`); the archive format is not
  documented in this repository yet.
- Player (0x348 bytes, `screen+8`): +0x18 a copy of the resource (0x374500), +0x2A0 the state playing, +0x33C the
  frame, **+0x2E4 the page** = the `page` field of the state last requested (0x374A3C/0x374B0C).
  `0x374B28(player, &state)` starts a state. The update functions test the page, not the state.

Options clip 0x5C7370, states registered by 0x12C1D4-0x12C8B0 (index: frames -> page; "used" = requested by
0x136560):

| idx | frames | page | use |
|---|---|---|---|
| 0 | 11-14 | 3 | enter |
| 1, 2, 3, 4 | 19-25, 30-36, 41-47, 52-58 | 3 | top-page highlights; the code uses 1 (Video), 3 (Audio), 4 (Gameplay): **2 is never used** |
| 5 | 63-63 | 3 | Cross on Video (`row+5`): a still frame |
| 6 | 119-129 | 5 | unused (page 5) |
| 7 | 134-141 | 6 | open Audio |
| 8 | 179-186 | 7 | open Gameplay |
| 9 | 70->63 | 3 | unused (reverse of a 63->70 transition that no state plays) |
| 10, 11, 12 | 129->119, 141->134, 186->179 | 3 | close page 5 (unused), Audio, Gameplay |
| 13, 14, 15 | 75-81, 86-92, 97-103 | 4 | unused (page 4 highlights) |
| 16, 17, 18, 19 | 146-152, 157-163, 168-174, 275-281 | 6 | Audio row highlights (`0x10+row`) |
| 20, 21, 22 | 191-197, 202-208, 213-219 | 7 | Gameplay row highlights (`0x14+row`) |
| 23 | 13->11 | 3 | leave Options |
| 24, 31-33, 34 | 285-292, 297-325, 292->285 | 6 / 3 | unused (a second Audio layout?) |
| 25-28, 36 | 240-269, 92-92 | 4 / 3 | unused (page 4) |
| 29, 30 | 106-116, 116->106 | 5 / 3 | unused (page 5) |
| 35 | 230 or 234 (0x4E5CAC) | 8 | unused |

37 of the 40 state slots are taken. Inferred: page 4 (three-plus highlight states, entered by frames 63->70) is the
NTSC Video Config page and state 2 the Controller Config row; PAL changed state 5 to the still frame 63-63 and sends
Video Config to the brightness screen instead.

## 3. Settings storage (verified)

- 0x5C3F80: saved settings (0x660 bytes, copied whole by 0x1AA900): +0 brightness float 0..1, +4/+8/+0xC music /
  effects / speech volume float 0..1, +0x10 audio output u8 0..3, +0x11 rounds u8 0/1 (3 or 1 rounds), +0x12 match
  time u8 0..2 (120 / 180 / infinite), +0x13 camera control u8 0/1 (also mirrored to 0x4B23F4).
- 0x5CA850: working copy edited by the pages, same layout (initialised by 0x12E120).
- Options dirty flags `0x5CA5B8+0x40` video, `+0x44` audio, `+0x48` gameplay; Triangle on the top page with any flag
  set opens "Save option settings?" (0x5CA3C8, 0x131540), else returns to the main menu.

## 4. Front-end Options screen 0x5CA5B8, update 0x136560 (verified)

Switch on the page:

- **Page 3, top** (cursor 0..2, wraps, `this+0x34`): Down/Up request state 1/3/4 for row 0/1/2. Cross: row 0 ->
  0x12ADD0, state 5, switch to the brightness screen 0x5CA410 (mode 2, its state 2), apply the saved brightness
  0x226E00, set up the dragon picture (0x134628) and the draw hook `*(0x4AE938) = 0x13A290`; row 1 -> state 7 and
  copies the saved audio settings to the working copy; row 2 -> state 8 and copies 0x5C3F91..94 to 0x5CA861..
  Triangle -> save prompt or main menu (state 0x17).
- **Page 6, Audio** (cursor 0..3): rows 0-2 volume bars, each its own animation player at 0x5C2BB0 + i*0x348
  (state `(vol+0.05)*10`, pictures), Right/Left +/-0.1 clamped, applied live (0x31C458/0x31C390 on 0x6FA978);
  row 3 audio output u8 0..3 wraps, applied by 0x37B890(0x757590, v). Square = defaults (0.9 / Stereo), Cross =
  accept (copy to 0x5C3F80, dirty +0x44, state 0xB), Triangle = cancel (restore, state 0xB).
- **Page 7, Gameplay** (cursor 0..2): rounds toggle, match time 0..2 wraps, camera toggle. Square zeroes the four
  bytes; Cross = accept (state 0xC, dirty +0x48); Triangle = cancel.

**Overlay draw 0x135F88** (slot 7): values and prompts only, in the font (verified):
- pages 0/3: "= Enter" / "~ Back" prompts (0x5B2+0x5B9, 0x5B3+0x5BA; x 0x19A or 0x1B8 by 0x4E5CAC);
- page 6: `text(0x5CB + audio output)` (Mono/Stereo/Surround/Digital) at (0x1A5, 0x12A; 0x13E if 0x4E5CAC);
- page 7: rounds and match time via `sprintf("%d")` (0x5738B8) or the infinity glyph string 0x5738C0 at x 0x184
  (0x17C for the glyph), camera `text(0x5D2 + v)` (Normal/Inverted) at (0x184, 0x10D; 0x121 if 0x4E5CAC);
- selected row alpha 0x7F, others 0x50, scale 0.9; then 0x135C68 (prompts per language).
- Text draw 0x2F5778(x, y, alpha, align, char *text, f12 scaleX, f13 scaleY); prompts 0x2F5188 / 0x2F6638;
  centred 0x2F53A0; text fetch 0x1E7158(id) (table pointer 0x5E3A68, count 0x4D7D94).

0x4E5CAC (written once at 0x2740AC, read by about 90 layouts) picks 512 rather than 480 lines in the animation
renderer (0x373ED8): it is the **PAL video mode flag** (inferred from that use). The port runs the game in NTSC mode
by default, so the second coordinate sets are the ones in use there.

## 5. Brightness screen 0x5CA410 = PAL "Video Config", update 0x134818 (verified)

Pages 0x12 first-boot calibration ("Press START button" 0x59A, Start continues), 0x11 calibration in the boot flow
(Accept goes on to the main menu), 0x13 reached from Options (Accept/Back return to 0x5CA5B8 with state 1). Value
`this+0x40` (0x5CA450) float 0..1, Left/Right -/+0.01, Square = 0 ("* Default"), Cross = accept (to 0x5CA850 and
0x5C3F80, dirty 0x5CA5F8), Triangle = cancel. Applied every frame by 0x226E00(v):
`*(int *)0x4F4F24 = (int)(v * 0.25 * 128)`. Prompts ("* Default", "< > Adjust", "= Accept", "~ Back") drawn at
per-language x positions (jump table 0x573880). The slider marker is the glyph string 0x573870 at x = 0xB0 + v*245.

## 6. Pause "Game Options" list, descriptor 0x4C7F28 (verified)

Descriptor of the generic text-menu engine (same layout as the old main-menu one at 0x4B1528): +0x08 name
("Option List" 0x578358), **+0x54 row table** (0x4C7EF0), **+0x58 draw callback** (0x1A8D20), **+0x60 event
callback** (0x1A91F0), +0x64 8, +0x68 0x14, **+0x6C cursor**. Box rectangle floats at +0x3C..+0x48 (inferred).

- Row table 0x4C7EF0: `{0x593 Music Volume, 0}`, `{0x594 Sound Effects, 0}`, `{0x595 Speech Volume, 0}`,
  `{0x596 Audio Output, 0}`, `{0x597 Brightness, 0}`, `{0x5D4 Camera Control, 0}`, `0xFFFFFFFF`. Handlers unused.
- Row count = entries before the terminator (0x19AAD8, no limit). The engine's row draw (0x198F80-0x1991D8)
  fetches each label with 0x1E7158 and draws it with the font (0x2F6A90); it draws a window of rows around the
  cursor when the count exceeds the visible count (`a1`, inferred to be the descriptor's +0x64 = 8) and wraps when
  flag 0x400 is set: more rows scroll rather than overflow (scrolling inferred, not tested).
- Event 0x1A91F0 `(desc, event)`, jump table 0x5783C0: 0 up, 1 down (wrap on flag 0x10), 2 left, 3 right, 4 accept
  (copy working -> saved, apply volumes, audio output, brightness, camera, close), 5 nothing, 6 back. Left/Right
  test the cursor: `<3` volume -/+0.1, `==3` audio output, `==4` brightness -/+0.1 (applied by 0x226E00 at once),
  `==5` camera toggle (blocked when 0x1666F8() == 2); **any other row does nothing**.
- Draw 0x1A8D20: prompt text 0x591 at (0x140, 0x172; 0x1C2 if 0x4E5CAC), then only the **selected** row's value,
  jump table 0x5783A0 on `*(0x4C7F94)`: volume and brightness bars (glyph string 0x578390 "-" repeated at x 0xE6 +
  20i, y 0x12C), audio output `text(0x5CB+v)`, camera `text(0x5D2/0x5D3)` or "Not Available" (0x1C3) centred at
  (0x140, 0x12C) by 0x2F53A0; **cursor >= 6 draws nothing** (`sltiu 6`).

## 7. Labels: pictures or text

- Front-end Options rows (Video/Audio/Gameplay Config, Music Volume, Rounds, ...), page titles and the volume bars:
  **pictures**, part of the localized clip asset (section 2). The code holds no reference to a row's picture: a row
  is only a frame range of the timeline (the state table), so there is no index, pointer or name to redirect.
  Where the pixels are uploaded: by the animation renderer (0x373DD0 and its callees; VRAM pools named
  "FRONTEND_VRAM" 0x581550 and "Menu Dynamic VRAM" 0x581538) - not traced further.
- Front-end values (Mono/Stereo/Surround/Digital, round and time numbers, Normal/Inverted) and the button prompts:
  **game text in the font** (section 4), so a port text id works for them.
- Pause "Game Options" rows and values: **font text** from the text table (section 6).

## 8. Hook plan

Tools available in the port: `runtime.replaceFunction(addr, handler)`, text ids appended by `installGameText`
(1751+), the host overlay of `patches/0076` (raylib, over the picture, with the picture rectangle), and guest
memory reserved by `patches/0071`.

### 8a. Pause "Game Options" (recommended first: native rows, game style, small)

1. At boot (after the ELF is loaded, before the first pause), build a new row table in guest memory reserved for
   the port: the six original entries, then `{port id, 0}` per PC row, then `0xFFFFFFFF`; write its address to
   `0x4C7F28+0x54` (0x4C7F7C). The descriptor is static data (verified: nothing else writes +0x54 for it).
2. Replace the event callback 0x1A91F0: if the cursor (`desc+0x6C`) is >= 6 and the event is 2/3, change the host
   value (and apply live if wanted); on event 4 also commit the host values, on 6 restore them; in every case then
   run the original (rows >= 6 are already no-ops there, and events 0/1 must reach it for the cursor and wrap).
3. Replace the draw callback 0x1A8D20: run the original, then for cursor >= 6 draw the value text the way row 5 does
   (0x2F53A0(0x140, 0x12C, 0x7F, 1, text) with a port text id such as "Smooth"/"Sharp", "Off"/"2x"/"4x").
   Calling guest drawing functions from a replacement needs the runtime's guest-call path (set a0-a3/t0, call the
   recompiled function); alternatively write the replacement as a small wrapper that calls the original first.
4. Risks: the visible count (+0x64 = 8, inferred) - up to two extra rows fit without scrolling; the box size
   (+0x3C..+0x48 floats, inferred) may need enlarging; the description box ("Option Description" 0x4C7FCC, draw
   0x1A9048) was not read; the cursor is stored in the descriptor (+0x6C), so a shorter table later must clamp it.

### 8b. Front-end Options

Adding rows to PAL Video Config is not possible as such: it is the brightness screen, with no row model. Choices:

1. **Re-enable the clip's page 4** (cheap test first): after 0x12AE70 has run, patch the Options resource entry 5
   (at 0x5C7370 + 8 + 5*16: `+4` first-1 = 62, `+8` last-1 = 69, `+0xC` page = 4) and in a replacement of 0x136560
   handle page 4 (highlights 13/14/15 and 25/27/28, close with state 9) - then screenshot. If page 4 shows the NTSC
   Video Config pictures (Brightness, Contrast, Widescreen, Progressive, Position), the Widescreen and Progressive
   rows can be driven by host code and their values drawn with the font in a replacement of 0x135F88 (On/Off are text
   ids 1481/1482). No new pictures are possible there: the rows are fixed by the clip.
2. **A fourth top-page entry**: state 2 (frames 30-36) is a highlight the code skips; a wrapper of 0x136560 that
   lets the cursor reach 0..3 in clip order (1, 2, 3, 4) shows whatever row picture is there (inferred: Controller
   Config). Cross on it can open the port's own settings screen (overlay, `z_settings_menu.cpp`) or page 5. Its
   label picture can only be changed by substituting texture pixels (a texture-replacement hook on the GS path,
   matched by the texture's hash) or by drawing a host picture over it with the overlay.
3. **New pictures in general**: re-use an unused picture slot and substitute its pixels (needs the texture hook),
   draw a PNG with the host overlay at the row's position (the game's coordinates mapped through the picture
   rectangle; follows the animation only if the port reads the highlight state), or edit the clip asset in the
   archive (format unknown; not recommended).
4. Values (On/Off, Smooth/Sharp, 2x/4x) are font text in any case: draw them in a replacement of 0x135F88 with port
   text ids, at the page's coordinates (both 0x4E5CAC variants).

Risks: 37 of 40 state slots are used (three free for new states); page and state numbers are shared by the update
and the draw (both must be replaced together); the brightness screen and the save prompt rely on the dirty flags
`0x5CA5B8+0x40..0x48`; English clip ids are set by an initialiser not found yet; the PAL flag 0x4E5CAC changes the
coordinates and one state.

### 8c. Routing Widescreen / Progressive

There are no such rows on PAL to route. If page 4 exists in the clip (8b.1), its Widescreen row can call the port's
aspect setting (and optionally the game's own setter 0x2268B0 with the aspect, which writes 0x4F4E08) and its
Progressive row the port's `PS2X_GS_PROGRESSIVE` equivalent; otherwise add them as rows of 8a.

## Next steps

1. Screenshot test of 8b.1 (page 4) and 8b.2 (state 2) with a small override; record what the frames show.
2. Read the pause list's description callback 0x1A9048 and the box geometry before adding rows in 8a.
3. If pictures are needed, decide between a texture-replacement hook and overlay pictures.
