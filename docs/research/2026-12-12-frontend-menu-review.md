# Review of the front-end menu code (cloud task 22, 2026-12-12)

Scope: `src/mksm_overrides.cpp`, from `kShapeDraw` (the clip shape hook) to `installFontLabels`, plus `hookedCall`,
`callGameFunction`/`callGameFunctionF` and `installGuestHook` that they stand on. Read only: no game, no build.
"Certain" = follows from the code as written; "inferred" = depends on how the game's font or screens behave, which
the code and the research notes do not show. Nothing was changed in the source (see the end).

## 1. Guest calls made while another guest call is in progress

Certain:
- `callGameFunctionF` saves the whole `R5900Context`, sets the argument registers, `$ra` = 8 (a word no code is at)
  and `f12/f13`, runs the function, resumes it while `pc != 8` (up to 2^24 times, covers the dispatcher returning
  early) and restores the context. So a hook may call the game from `Before` (at the function's entry, `$sp` not yet
  lowered: the callee builds its frame below it, which is safe on the PS2 ABI, no red zone) or from `After`.
- `callGameFunction` (the older variant, no resume loop) is used only at 2950 (`kDrawCenteredText`); an early return
  to the dispatcher there would log "stopped at" and the context is restored anyway.
- The redraw of the fourth value box (`shapeDrawAfter` -> `callGameFunctionF(kShapeDraw)`) goes through
  `runtime->lookupFunction(kShapeDraw)`, i.e. through the hook's own wrapper. Order in `hookedCall`: `pendingReturn` is
  cleared **before** `After` runs, the nested `Before` sets it to 8 and the nested `After` clears it again, and both
  `shapeDrawBefore` and `shapeDrawAfter` return at once on `g_feInRedraw`. So that nesting is correct.
- The matrix words written for the redraw (`kShapeMatrix` +0..+20) are restored after it (`savedX`, `saved`), and the
  `g_shapeRestore` list is drained before the redraw.

Certain, a weakness: `GuestHook::pendingReturn` is a single slot. If the hooked function is entered again from inside
itself (the hook's `Before` runs for the inner call and overwrites `pendingReturn` with the inner return address, the
inner `After` clears it), the **outer `After` never runs**. For `g_screenRenderHook` (0x377EB8) that would leave
`g_renderingOptions` true, skip `mainRenderEnd`, `screenRenderAfter`'s restore of the Quit Game dialog title
(`g_quitTitleSaved`) and the PC row drawing for that frame. Whether the game renders a screen from inside another
screen's render (the confirm dialog is drawn through the same function, `screenRenderBefore` tests for it) is
**inferred**: not known from the code. A frame in which the outer `After` is lost would show the PC Settings row
missing for one frame, which is what a flicker looks like.
Windows check (cheap, no fix yet): see "Diagnostic to add" below.

Inferred: `kPlayState` (0x374B28, `playOptionsState`) and the screen-change calls (0x374D40, 0x377FD8, 0x131148,
lines ~4603) are not "short leaf-like work"; if one reaches a scheduler checkpoint (a syscall that switches thread)
from inside a hook, the EE thread is switched in the middle of a host call. Nothing in the code shows that they do;
the font calls (`kFontMeasure`, `kFontDraw`, `kFooterGlyph`, `kFooterText`) only append to a queue (research note
2026-12-10-frontend-labels.md, section 3), so they cannot.

## 2. State left set when Options is left by another path

Flags: `g_fePcRow`, `g_fePcPage`, `g_fePcClosing`, `g_fePcCursor/First`, `g_feHighlight`, `g_fePageHighlight`,
`g_fePcRowLevel`, `g_fePageLevels`, `g_feBoxes`, `g_feLast`, `g_feValueBoxes`, `g_feRedraw`, `g_fePadSwapped`.

Certain:
- Reset when the Options page is neither the top page nor the Gameplay page: in `screenRenderAfter` (the three
  flags) and in `optionsUpdateBefore` (the same three). Triangle on the PC row clears `g_fePcRow` itself.
- **Not reset when Options is left from the top page or the Gameplay page by a path that is not Triangle on the PC
  row or Square/Triangle on the page**: both functions stop running once the screen is gone, so the flags keep their
  value until the next visit. If `g_fePcRow` is true on the next entry, the first update (page == top) sees
  `g_fePcRow` and answers input as if the cursor were on the PC row while the game's own cursor is on row 0.
  Paths where this can happen: any forced screen change (a level start cannot happen from Options; a memory card or
  disc error dialog during Options; the game's own timeout) while the cursor is on the PC row. Likelihood: low,
  inferred, the main-menu and Options screens are not left except by Triangle in the game as far as the notes show.
- `g_feLast` and `g_feValueBoxes` are kept across visits and `feBox()` falls back to `g_feLast` when the current
  render has not seen a role yet. On the first frame of a new visit the PC row and the star are therefore placed
  from the previous visit's boxes (the same layout, so harmless in practice, but alpha is taken from `g_feBoxes`
  only: `feFade` returns 0 when no row has been seen, which hides the row for that frame, not shows it stale).
- `g_fePadSwapped` is reset in `optionsUpdateBefore` and restored in `optionsUpdateAfter` (same single-slot
  `pendingReturn`, same weakness as above): if `After` were skipped, the pad words stay overwritten until the next
  update that sets them, i.e. a lost button press, not a crash.
- `g_fePcRowLevel`/`g_fePageLevels`: updated only from `screenRenderAfter` in the Options screen, so they do not move
  while another screen is up; harmless.

## 3. The label string ring (`g_labelText`, 256 slots of 96 bytes)

Certain: `labelString` advances `g_labelTextSlot` by one for **every** call, and `fontText` makes one call per font
draw, so one label (`drawLabelText`) takes 9 slots (4 corner halos, 4 edge halos, the letters), and each of the
page's value strings, arrows and footer pieces one more. The slot is never reset per frame. Text longer than 95
bytes is cut at a byte (could split a UTF-8 sequence of a translation: certain, rare).

Estimate of slots used per frame (certain from the call counts, 9 per label):
- main menu with Continue and Quit Game: 8 rows + the title = 9 labels = 81 slots (+ details line of Continue);
- Options top page: title + 4 rows = 45; PC Settings page: title 9 + 4 rows x (9 + 1 value) + 2 arrows +
  footer (3 glyphs + 3 texts + 2 measuring strings) = about 62.
So one frame stays well under 256, and a string is overwritten only after about 3 frames at the main menu's rate.

Inferred: the game's font queue copies the text (the notes: "up to 0x7F strings, 0x3F00 bytes of text": a text buffer,
which means copies; 0x3F00 / 0x7F = 126 bytes per string). If it copies, the ring is only a scratch area and reuse
cannot flicker. If it kept the pointers until the end of the frame, 256 slots still hold more than two full frames of
the heaviest screen, so reuse inside a frame cannot happen either. Conclusion: the ring is **not** a flicker cause
unless a screen queues more than ~250 draws in a frame (none does today). Suggestion (not done): one slot per label
instead of nine (the same text pointer for the nine draws) would cut the use by 8x; it cannot change what is drawn.

## 4. How many font draws one frame queues

Certain: each label = 9 queued strings (the glow offsets, `drawLabelText`). The font instance holds up to 0x7F = 127
strings (research note). Per frame: main menu 9 labels x 9 = 81, plus the game's own strings (version, footer,
prompts: unknown, a handful); PC Settings page 9 + 36 + 4 values + 2 arrows + 6 footer = 57 plus the game's.
So the main menu is the closest to the limit: **81 of 127 before the game's own strings**. With Continue's details
line (a second `drawLabelText`, line 4393: +9) 90, and the Quit Game row 9 more are already counted in the 8 rows.

Inferred (needs the queue's behaviour when full, not known): if a frame queued more than 127, the strings drawn last
(in the main menu: the Quit Game row and later game text) would be dropped, silently, and which ones are last can
change from frame to frame with the fade (a row at alpha < 5 draws no halo: `fontText` returns on `alpha == 0`, so
the number of draws changes by up to 8 per label while a row fades) - a flicker of exactly that kind. Today's counts
are below the limit, so this is a candidate only if the game's own strings take more than ~35 on that screen.
Windows check: read the font instance's queue count after the frame (the object 0x37F930 -> 0x37E878, field not
known) or log how many `kFontDraw` calls one frame makes (a counter in `fontText` and the other `kFontDraw` calls,
printed once a second under `MKSM_TRACE_LABELS`).

## 5. Other things noticed

- `fontText` passes the colour as `-colour` (negative) with alpha capped at 128: the Options overlay uses the same
  convention (inferred from the research note), no issue.
- `drawLabelText` alpha: `a / 5u`, `a * 45u / 100u`, `a * 9u / 10u` integer divisions: a row at alpha 1 (the minimum
  `std::max(..., 1u)` the callers pass) draws only the letters at 0 (`1 * 9 / 10 == 0`), so nothing: the row is
  invisible at alpha 1 and 2 (halos 0, letters 0 and 1) - a fade-in of a PC row starts one or two frames later than
  the clip's own rows. Certain; visible only as a very short delay, not a flicker.
- `g_labelTraceSeen` is guarded by a mutex but everything else here runs on the game thread; fine.

## Diagnostic to add on Windows (not added: this file cannot be built here)

1. In `hookedCall`: when `Before` is about to run and `Hook->pendingReturn != 0u`, log once per hook
   `[mksm-hooks] <name> entered again before its After` (under `MKSM_TRACE_LABELS`). Answers section 1.
2. A frame counter of font draws (section 4), printed once a second under `MKSM_TRACE_LABELS=1`.
3. Run: `MKSM_TRACE_LABELS=1`, main menu and Options (PC Settings page), look for those two lines.

## Source changes

None. Everything above that could be fixed (one ring slot per label; clearing the flags when the screen object's
state changes; a small stack for `pendingReturn`) changes behaviour or code paths that only a Windows run can check,
and none is clearly wrong today.
