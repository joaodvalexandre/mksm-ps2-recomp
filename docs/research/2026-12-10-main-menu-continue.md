# Main menu and a "Continue" row (static analysis, 2026-12-10)

Static analysis of the PAL ELF (`SLES_535.24`) only: nothing was run or built. **V** = read in the disassembly (or in
the ELF's data), **I** = inferred, **?** = not known. Addresses are EE addresses. Builds on
[2026-12-10-options-menu.md](2026-12-10-options-menu.md) (screen framework, sections 2 and 4) and
[2026-12-10-frontend-labels.md](2026-12-10-frontend-labels.md) (label pictures and their replacement by font text).

## Summary

- The main menu is the screen object **0x5CA578** (vtable 0x573AF8), update/input **0x135528**, six rows, cursor at
  **0x5CA5AC** (`this+0x34`, 0..5). Row actions are a 6-entry jump table at **0x5738A0**. Rows are pictures of the
  clip (resource 0x5C6950), the highlight is one of six fixed animation states: there is no row table to extend, a
  seventh row has to be a virtual row of the port (as "PC Settings" is in Options).
- Load Game (row 3, 0x135A34) does a memory-card read **in the same frame** (`0x1A72E8` then `0x1A7B78`, result 1 =
  ok, stored at 0x4AFE8C), rebuilds four unlock lists and pushes the Load Game screen. It shows no card-check box.
- The load itself is **0x130470**, a callback run when the front end exits (`0x377FF0(screen, 0x130470)`): it copies
  the slot `*(0x5CA3BC)+1` into the current game record, frees the save buffer, sets the map and a few flags,
  assigns the controller port and starts the game. It needs no dialog. It can be started from the main menu.
- Slots hold **no wall-clock timestamp**. Slot +0 is the accumulated play time in 60 Hz frames. "Most recent" needs
  port-side tracking (recommended: wrap the load `0x1DAA18` and the save `0x1D2618`, keep the last slot in a file),
  with "longest play time" as the fallback.

## 1. The main menu screen

### Object and vtable (V)

| item | value |
|---|---|
| object | `0x5CA578` (static, built by 0x139A30; fields at construction all 0) |
| vtable | `0x573AF8` (8-byte entries `{s16 delta, s16, u32 pfn}`, pfn at +4 of the entry) |
| slot 1 dtor / 2 reset | 0x139F48 / 0x139FA8 |
| slot 3 enter | **0x13A350**: `0x377DC0(this, *(0x4AEE54), 1, 0)` = creates the animation player (`this+8`) from resource 0x5C6950; does not touch the row |
| slot 4 update + input | **0x135528** `(this, u32 *repeat, u32 *pressed)` |
| slot 5 render | 0x377EB8 (base: slot 7, then the clip render) |
| slot 6 per-frame extra | **0x1352E8** (plays/stops the menu sounds by the clip's frame: states 8, 10, 12, 14, 16 up to frames 0x6A..0xEB, calls `0x12E198`/`0x12E210`; no input) |
| slot 7 overlay | 0x377BF8 (nop) |
| row | `this+0x34` = **0x5CA5AC**, 0..5, kept when the screen is left (enter does not reset it; the Load Game and Options handlers reset *their own* rows) |
| animation player | `this+8`; page `player+0x2E4`, state `player+0x2A0`, frame `player+0x33C`, ready flag `player+0x340` |

The caller is the front end's per-frame function 0x129148, through the stack processor `0x377548(0x755C98, &0x5C3F60,
&0x5C3F64)`: the update is called only if the top screen's state (`+0x18`) is 0, `player+0x340 == 1` and `*(0x52B01C) ==
1` (the front end loop's "running" flag). `*repeat` = 0x5C3F60 (Up/Down/Left/Right with auto-repeat), `*pressed` =
0x5C3F64 (edge-triggered Cross/Triangle/Square). Both words are of the first port that has input.

### The update 0x135528 (V)

1. `s3 = 0x378B90()`: number of connected pads on ports 0 and 1 (via 0x2C71D8).
2. If `s3 < 2` and the row is 1 or 2 (Ko-op, Versus): draws the hint text id **0x5B8 (1464, "Need 2 controllers")**
   (id 0xEA = 234 with the PAL flag 0x4E5CAC) with the font call 0x2F6638 at x 0x64, y 0x19A (or 0x1B0).
3. Idle effect: while the page is not 0x13 it pulses 0x5C2520 / 0x5C2868 (0x374D90/0x374DA0/0x374D40) and, with the
   timer at 0x4AE93C, a random delay at 0x4AFE80/0x4AFE84 (cosmetic).
4. Input is read only if `player+0x2E4` is **0 or 2** (idle pages; the others are the select/leave animations).
   If the page is 2 it calls `0x12E198` first (stops the leave sounds).
5. **Up** (`*repeat & 0x1000`): sound `*(0x52AD00)()`, `0x374D40(0x5C2520)`, row-- (0 wraps to **5**), then requests the
   animation state `row+1`: `0x374B28(player, &state)`.
   **Down** (`& 0x4000`): same, row++ (5 wraps to **0**), state `row+1`.
   Left/Right do nothing. **Cross** (`*pressed & 0x40`): see below. There is no Triangle/Start/Square handling.
6. **Cross** (0x135828): `0x12ADD0()` (stops the looping effect 0x4AE940), `0x374D40(0x5C2520)`, `*(0x4AEF00) = 0`,
   then `jr` through the table **0x5738A0** on the row (`sltiu 6`):

| row | label (disc text id) | handler | what it does |
|---|---|---|---|
| 0 | Single Player (1436) | 0x135878 | accept sound `*(0x52ACF8)()`, anim state **7**, `0x12A9D0(0x50, 0xEB, 0x1C)`, switch to the screen 0x5CC8F0 (mode 2) with `0x377FD8`, `0x378778(0x5CC910, pressed)` (records which port pressed), `0x13B4C8(0x5CC8F0)`, `0x377F80(...,{0})` |
| 1 | Ko-op (1437) | 0x135900 | if `s3 < 2` only the back sound `*(0x52ACFC)()`; else as row 0 with state **9** and `0x5CC8F0+0x3C = 1` (2-player flag) |
| 2 | Versus Mode (port label; disc "Versus" = 1441) | 0x135998 | same, `s3 < 2` -> back sound; state **0xB** |
| 3 | Load Game (1438) | **0x135A34** | see section 3 |
| 4 | Options (1439) | 0x135B30 | state **0xF**, `0x12A9D0(0x30, 0xBC, 0x1C)`, `0x377FD8(this, 0x5CA5B8, 2)`, Options row = 0, `0x12AC00`, `0x12AD70` |
| 5 | Kontent (1440) | 0x135BB8 | state **0x11**, `0x377FD8(this, 0x5CA608, 2)`, row 0, `0x12AC00`, `0x12AD10` |

`0x12A9D0(a, b, c)` only stores three globals (0x4AE92C, 0x4AE930, 0x4AE928: where the transition effect draws);
`0x377FD8(this, next, mode)` sets `this+0x14 = next`, `this+0x18 = mode` (2 = push `next`, 1 = pop to it, 3 = exit and
call `this+4`), `next+0x18 = 0`. Anim states: idle highlights **1..6** for rows 0..5; select animations 7, 9, 0xB, 0xD,
0xF, 0x11 (each followed by its reverse, 8, 10, ...).

### How the rows are drawn and how the highlight follows (V from the clip table, I for the picture details)

- The six words are **pictures** inside the language's clip asset (clip ids 0x58 en, 0x59-0x5C others), not font text
  (the labels doc). The row highlight is the clip's idle animation of state `row+1`; the clip table (constructor code
  at 0x12B4FC.., resource 0x5C6950, frames of the clip) is: state 0 intro 5-14; **1..6 = 19-25, 30-36, 41-47, 52-58,
  63-69, 74-80** (one highlight per row, fixed: **no seventh**); 7: 96-111 Single Player, 8: its reverse; 9: 159-174
  Ko-op; 11: 182-197 Versus; 13: 202-217 Load Game; 15: 226-241 Options; 17: 255-270 Kontent; 19: 272-275. The
  selected label is drawn at alpha 127, the others at 38 (GS capture in `2026-12-10-menu-labels-and-font.md`: labels at
  x 88.8, rows 14 field lines apart).
- The port already hides these pictures by the shape hook 0x22F510 and draws the word in the game's font
  (`kMenuLabels`, `MKSM_FONT_LABELS`; main menu CRCs for texts 1436, 1437, port "Versus", 1438, 1439, 1440). A new row
  can use the same machinery (`drawLabelText`, `fontText`), the star/sparkle shifting of the PC Settings row (element
  matrix Y at 0x4F45D0+20) and the clip's highlight state played again.
- The text **"Continue" exists: game text id 420 (0x1A4)**, the pause menu's first entry (table 0x4C72C8). It is not
  in the main menu's clip.
- Space above Single Player and the box coordinates of the rows in frame pixels: **?** (needs one `MKSM_TRACE_LABELS`
  run of the main menu; static reading cannot tell if a row fits above row 0 without moving the others).

## 2. Screen stack and how screens exit (V)

- Stack at 0x755C98: `+0` count, `+4..` 32 screen pointers. Main menu is pushed at boot (anim 0x5CA410 below it
  while calibrating).
- State (`screen+0x18`): 0 idle (input runs), 1 pop, 2 push `screen+0x14`, 3 **exit the front end** (0x377548 at
  0x3776BC: if `player+0x340 == 1` it stores `*(0x52B01C) = 0` and calls `screen+4` with the screen in `a0`; the front
  end loop `0x141648` (game mode 8, registered at 0x1D8C34) runs 0x129148 while `*(0x52B01C) == 1`, so it ends right
  after the callback, then 0x12A338 shuts the front end down and the mode returns 3 = the game).
- `0x377FF0(screen, fn)`: if `screen+0x18 != 3` then `screen+4 = fn`, `screen+0x18 = 3`.
- Other exits use the same call: the arena select's Cross stores the map in 0x5E32C4/0x642AB0 and calls
  `0x377FF0(arena, 0x13FED8)` (new game, V by 0x13E7C0).

## 3. Load Game: the row, the screen, the load (V)

### The row (0x135A34)

1. Accept sound `*(0x52ACF8)()`.
2. `0x1A72E8()` = `0x1A7498(0x5D5750, *(0x584C68))`: allocate the save buffer object if `*(0x5D5750) == 0` (heap id
   `*(0x584C68)`, size from 0x1A75D0 + 8), clear it, `0x1A6680` (nine empty slots).
3. `0x1A7B78()`: (wraps 0x200D88 / 0x305490 ... 0x3784D0 / 0x200E48) `0x1A6BC0(0x5D5758, 0, 0)` reads the card through
   the memory card engine `0x219F78(0x669590, ...)`: status 2 (ok) copies the header (0x40 bytes) to **0x5E8580**
   (a 512-bit table), the options (0x660) to 0x5C3F80 and the world data (0xC84) to **0x5C9010**, and returns 1; 3, 4,
   5 return 0. This is the "check" (about 2 s here, the QOL entry "Saved games kept loaded"). Result stored at
   **0x4AFE8C**. (The game's card prompts are hidden by the port at this point, `MKSM_BOOT_MESSAGES`.)
4. Result 1: `0x13AB20`, `0x13ABF0`, `0x13ACC8`, `0x13AD88` (rebuild the lists at 0x5D5150, 0x5D5... of unlocked
   items from 0x5C9010 through `0x1C20C8/0x1C2120/0x1C2070/0x1C2178`, counts at 0x5D BC70..+0xC), anim state **0xD**,
   `0x374D40(0x5C2520)`, `0x12A9D0(0x34, 0x85, 0x1A)`, `0x377FD8(this, 0x5CA388, 2)`, `0x5CA388+0x3C = 0xF`
   (entry delay), `0x5CA388+0x34 = 0` (row), `0x377F80(0x5CA388, {0})`, `0x12ABA8()` (effect).
   Result != 1: `0x1A7408(0x1A72D8())` frees the buffer, `0x12ACB0()` (effect); the screen stays (no message box in
   the port).

### The Load Game screen 0x5CA388 (V, plus the old notes)

Vtable 0x5735C0: enter 0x12FC90 (resource 0x5C70E8, `+0x3C = 0xF`), update/input **0x12F728**, per-frame **0x12E970**
(counts `+0x3C` down; polls the card with `0x21E8A8`; on a card change or a count it reads the card again,
`0x4AF214 = 1`, `0x1A7B78`, and on failure clears all nine records), rows+footer **0x12EC00** (called from the base
render, rebuilt every frame; draws only when `+0x3C == 0`; footer `0x12E760`). Row `+0x34` = **0x5CA3BC** (0..8, nine
rows, wraps). Up/Down as the main menu with state `row+1`. **Cross** on a used row (`slot+0x84 == 1`):
sound, `+0x3C = -1`, `0x377FD8(this, 0x5CA3C8, 2)`, then
`0x131148(0x5CA3C8)` (Yes/No dialog, mode 1, text 1438 title, options 1451 No / 1450 Yes) if `slot+0x88 == 0`,
else `0x131498` (mode 6, text 231 "Player 2 Press START button to Confirm") and `0x378778(0x5CA3E8, pressed)`.
**Triangle**: row = 0, back sound, state 0xA, `0x377FD8(this, 0x5CA578, 1)`, `0x4AFE8C = 0`, `0x4AF210 = 0`, frees the
buffer, effect 0x12ACB0.

### The dialog and the call to 0x130470

Dialog screen 0x5CA3C8 (vtable 0x573768, input 0x1306B0, mode `+0x3C`, option list `+0x0C` whose `+0x0C` is the
choice, **controller port `+0x2C`**, second port `+0x30`). Mode 1, Cross on **Yes** (0x1309DC): if `+0x2C == 2` (the
default: "both") `0x378778(0x5CA3E8, pressed)` stores the port that pressed in `+0x2C` (`0x2C75C0` returns 0 or 1 from
the pressed words of the pad blocks at 0x6B4630+0x24+port*0x98), then **`0x377FF0(0x5CA3C8, 0x130470)`**. No further
confirmation: the next frame the callback runs.

### 0x130470 (V)

```
slot = *(0x5CA3BC) + 1                              ; 1-based, 1..9
0x1DAA18(0x5E12C8 /*unused*/, slot)                 ; copy slot -> current game record
0x1A7408(0x1A72D8())                                ; free the save buffer (0x5D5750 object)
0x1DB300(cur+0xD4)                                  ; difficulty tuning at 0x682B80 (0,1,2)
map = cur+0xC8 ; *(0x642AB0) = *(0x5E32C4) = map    ; the level the game mode starts
*(0x5D214C) = 1 ; *(0x4B100C) = 1 ; *(0x4B1000) = 1 ; (0x5D214C = 0x5D20E0+0x6C: the pause/game manager's flag)
0x2C7038(0, *(0x5CA3C8+0x2C)) ; 0x2C7058(0)         ; player 1 -> that pad port, enabled (table 0x50BEE0, 8 bytes a player)
if cur+0x88 == 1 (Ko-op) { 0x166330(1); 0x2C7038(1, *(0x5CA3C8+0x30)); 0x2C7058(1) } else 0x166330(0)
```

`0x1DAA18(_, slot)` (V): `memcpy(*(0x4D8E70), slotRecord(slot), 0x5430)` (the current record, a heap block of two
records, pointer at 0x4D8E70 set by 0x1D3FF0), `cur+0x84 = 1`, then the two player objects `0x283E08(0x68C890, 1/2)`
get their position from the record (`+0x4BC0..+0x4BC8`, `+0x4C20..+0x4C28`). `0x166330(n)` copies the 0x40 / 0x660 /
0xC84 areas into the per-player copies at 0x5D4428/0x5D4468/0x5D4AC8 (n = 0) or 0x5D2AA0 (n = 2) (V by the copies,
purpose I). `0x141918(slot)` (called from the debug menu, 0x13F7E0) is a shorter load of the same record (sets
0x4B1000, 0x5D214C, the map; **no** buffer free, port, 0x4B100C or 0x166330): do not use it for Continue.

After the callback the front end exits (section 2); the game mode 3 starts the map in `*(0x5E32C4)` with the record
`*(0x4D8E70)`. The port's `MKSM_TRACE_ROOM` shows the room.

### Can it be started from the main menu? (I, from the above)

Yes. It needs: (a) the save buffer loaded (`0x1A72E8` + `0x1A7B78` ok): `0x1DAA18` reads the slot through
`0x1A72D8`/`0x1A7600` and the buffer is **not** resident at the main menu (the Load row allocates it; the Load screen
and 0x130470 free it); (b) `0x5CA3BC` = slot - 1 (the only place the slot index comes from); (c) `0x5CA3C8+0x2C` = the
port (0 or 1; 2 = both is the unset default and would leave the input of both ports on player 1 as for the dialog;
set it with `0x378778(0x5CA3E8, 0x5C3F64)` during the press, or write 0/1 at 0x5CA3F4 (0x5CA3C8+0x2C)); (d) for a Ko-op slot also
`0x5CA3C8+0x30` (second port): skip Ko-op slots (+0x88 == 1) for Continue; (e) then
`0x377FF0(0x5CA578, 0x130470)` on the main menu itself (any top screen works: the processor only needs `+0x18` and
`player+0x340 == 1`). The Load row's other work (unlock lists 0x13AB20..0x13AD88, 0x4AFE8C) should be done before, as
it is built from the card data the read just loaded.

## 4. Save data fields and a "most recent" order

Slot record (0x5430 bytes, `0x1DA850(i)` = buffer slot base `+ (i-1)*0x5430`; file offset 0x1328 + (i-1)*0x5430) (V
from 0x12EC00, 0x1D2618, 0x130470, 0x1DAA18):

| offset | field |
|---|---|
| +0x00 | **play time in 60 Hz frames** (the Load row shows `%dh %dm`: `/216000`, `% 216000 / 3600`) |
| +0x04 | text label sprintf'd at save: `"%s.%3d.%02d:%02d:%02d"` (fighter name, map id, h:m:s) or `"Ko-op.%3d.%02d:%02d:%02d"` (0x57ECD8 / 0x57ECB8): a memory card comment, not a date |
| +0x84 | 1 = used |
| +0x88 | 1 = Ko-op (two players) |
| +0xA4, +0xA8..+0xC4 | cleared by the empty-slot builder (flags) |
| +0xC8 | map id (level name by `0x12E528`; written to 0x5E32C4/0x642AB0 on load) |
| +0xCC, +0xD0 | fighter ids (names by 0x1E7130 / 0x12E630) |
| +0xD4 | difficulty (0..2, `0x1DB300`) |
| +0xD8 | -1 when empty; a value of `*(0x29A510())+0x24` when saved (**?** unknown) |
| +0xDC | progress percent (float to int) |
| +0xE0 | cleared with the others (**?**) |
| +0x4BC0.. / +0x4C20.. | player 1 / 2 positions (x, y, z floats, and a saved copy) |

- There is **no date, no wall-clock time and no save counter**. The file's modification time covers all nine slots.
- The save function **0x1D2618(_, slot)** (and 0x1D2B20, the same for the checkpoint copy at `cur + 0x5430`):
  `slot == -1` picks the first free slot among **1..8** (slot 9 is only chosen by the menu; if all of 1..8 are used it
  uses slot 1), writes the label, the progress and `+0xD8` into the current record, then `memcpy(slot, cur, 0x5430)`.
  Its callers: the save menu `0x1A44B8..0x1A4568` (cursor + 1) and the autosave paths. It records **no** "last slot".
- Play time is monotonic along one campaign (a slot saved from a loaded slot has more time) but not across campaigns,
  so "max +0" can choose a long old campaign over a short newer one.

Recommended order for Continue (all port side):
1. Remember the last slot touched: wrap **`0x1DAA18`** (every load path calls it: 0x130470, 0x141918, the in-game
   list 0x1A519C; argument `a1` = slot 1..9) and **`0x1D2618`** (after it returns, find the slot whose 0x5430 bytes
   equal the current record `*(0x4D8E70)`; or take `a1` unless it is -1). Store `slot` and the slot's `+0` play time in
   a small file beside the save (`game\mc0\BESLES-53524\continue.txt`) or in `settings.ini`.
2. On use, accept the stored slot only if it is still used (+0x84 == 1), not Ko-op (+0x88 == 0) and its play time still
   matches; else fall back to the used, non-Ko-op slot with the largest `+0`, ties to the higher index.
3. The row is hidden when no such slot exists. To decide at menu time without the card read, parse the save file
   directly as `deleteSavedGame` does (CRC-32 at 0, `*(0x5D5750)` layout == the file, slots from 0x1328, +0x84, +0x88,
   +0); `kSaveFileSize` is 0x308DC.

## 5. Recommendation

**Call the game's own exit path directly; do not script the Load Game screen.**

Why not drive the Load Game screen: it needs the main menu row to push it (anim 0xD, 0xF frames of entry delay, input
only live at `+0x3C == 0`), then a Cross on the row, then the dialog's animation, a cursor move to Yes (the default
option is No, index 0) and a second Cross, each gated by animation pages: about five waits of unknown length, pad
injection through the `0x5C3F60/64` words as in the Options hook. Slow and fragile (a pad script is also needed to
keep the input from the player's hands out of it).

Direct sequence (a wrapper of 0x135528 or a hook before it, run when Cross is pressed on the virtual Continue row):

```
*(0x52ACF8)()                      ; accept sound (as the row)
0x12ADD0(); 0x374D40(0x5C2520)     ; what the Cross prologue does
0x1A72E8(); ok = 0x1A7B78()        ; the card read, synchronous (~2 s today)
*(0x4AFE8C) = ok
if ok != 1 || no usable slot { 0x1A7408(0x1A72D8()); *(0x4AFE8C) = 0; play 0x12ACB0(); return }
0x13AB20(); 0x13ABF0(); 0x13ACC8(); 0x13AD88()
slot = pick (section 4)
*(0x5CA3BC) = slot - 1
*(u32*)(0x5CA3C8 + 0x2C) = port that pressed      ; 0x378778(0x5CA3E8, &0x5C3F64) or 0/1 by hand
0x374B28(player, &0xD)  (optional: the clip's Load Game select animation, like the row, for a transition)
0x377FF0(0x5CA578, 0x130470)                       ; exit the front end and load
```

Calling conventions in the port: `callGameFunction` takes integer arguments only (floats in `callGameFunctionF`); the
row-text and star machinery is already in the override module (`fontText`, `drawLabelText`, `playOptionsState`,
`feSetPad`, the shape hook). The virtual row follows the PC Settings pattern: keep the game's cursor at 0 or 5, treat
Up from row 0 (and Down from row 5, if Continue sits at the end of the wrap) as a move to the Continue row with its
own highlight level, give the game cleared pad words while on it (so it does not move its row), and on Down/Up give it
the press that moves the cursor back (`feSetPad`).

### Risks

- **Layout**: no clip highlight and probably no room above Single Player (the six labels are 28 frame lines apart from
  y ~?): placing "Continue" needs one traced run (`MKSM_TRACE_LABELS`), and the star/streak shape must be moved onto
  the new row (done for PC Settings, Options row 4). The Ko-op hint and the clip's six idle states stay unchanged.
- **Card read blocks the frame** (about 2 s, as Load Game does today); the port's planned "saved games kept loaded"
  would make it instant, and then `0x1A72E8/0x1A7B78` can be replaced by a copy.
- **Port assignment**: 0x2C == 2 (unset) is legal for the dialog path but 0x130470 passes it to `0x2C7038`; use 0 or 1
  (the port that pressed) so one controller with a keyboard works. Ko-op saves need `+0x30`: skip them.
- **Buffer lifetime**: 0x130470 frees the buffer; a Continue that fails after 0x1A7B78 must free it itself
  (0x1A7408), as the Load row does, or the next Load Game reuses a stale buffer (0x1A7498 clears it, so it is only a
  leak of the card read, not corruption).
- **Slot tracking**: wrapping 0x1D2618 needs the same "wrapped at its resume entries" care as the other wrappers; a
  save that fails on the card (port disk full) would still be recorded: record only after the file write succeeds, or
  validate with the stored play time as above.
- **Unlock lists/world data**: only the card read fills 0x5C9010 and 0x5E8580; skipping step 0x1A7B78 (for example by
  keeping the buffer "kept loaded") must copy them as 0x1A6BC0 does.
- **State 3 on the main menu** instead of the dialog was not exercised by the game itself (it uses the dialog or the
  arena select as the exiting screen): by 0x377548 the screen's own `+0x04`/`+0x18` and `player+0x340` are all it
  reads, so it should work, but it is the first thing to verify in a run (the music effect 0x4AE940 is stopped by
  0x12ADD0 as for every row).

## Verified by code reading vs guessed

- V: object, vtable, update flow, row table 0x5738A0 and all six handlers, the 0x1352E8 conditions, states 1..6 and the
  select states, the Load row sequence, 0x1A6BC0's statuses and copies, 0x12F728 and the dialog path, 0x130470,
  0x1DAA18, 0x141918, 0x1D2618's slot choice and record writes, the display of +0, +0x84, +0x88, +0xC8, +0xCC/+0xD0,
  +0xDC, text ids 420, 1436-1441, 1450, 1451, 231, 1464 (from the exported English text in the scratchpad).
- I: the meaning of 0x166330, 0x5D214C, +0xD4 as difficulty, +0xD8, port semantics of `0x2C75C0`'s -1/2, the
  state-3 exit from the main menu working as from the dialog, the buffer not being resident at the main menu.
- ?: the main menu's box coordinates and free space; what `+0xD8`/`+0xE0` hold.
