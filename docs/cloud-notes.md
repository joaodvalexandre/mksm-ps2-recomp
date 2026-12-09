# Cloud notes - 2026-12-09, task 12 (save tool)

Branch `cloud/2026-12-09-save-tool`, from `origin/vu1-native`.

## Done (verified by tests on Linux: 12 unit tests, `python3 -I -m unittest discover -s tools/tests`)
- `tools/save_tool.py`: info, verify, fix-crc, delete <n>, backup; backup before every write; size and slot checks.
- Row added to `AGENTS.md`; task 12 ticked; `docs/MKSM.md` section added.

## Inferred / not verified
- Word +0xDC as Progress percent is a guess. Player, Level and Time column offsets are unknown.
- Not run on a real save (none available here).

## How to verify on Windows
1. Copy `game\mc0\BESLES-53524\BESLES-53524` somewhere; `python tools\save_tool.py info <copy>`: expect `crc ... (ok)`,
   the used slots, and compare the "word +0xDC" value with the Progress column of the Load Game screen.
2. `python tools\save_tool.py delete <copy> 1`, then `verify <copy>` prints `ok`; load it in the game: row 1 is Empty.
3. `python -m unittest discover -s tools\tests` prints `OK`.

## Left
- Decode the Player/Level/Time offsets (compare `info` output with the screen) and fix the +0xDC guess.

# Cloud notes - 2026-12-09, task 15 (text pack checker)

Branch `cloud/2026-12-09-text-pack-checker`, from `origin/vu1-native`. Tasks 12, 13, 14 were done earlier today on
unmerged branches (`cloud/2026-12-09-save-tool`, `-resume-wrap`, `-second-monitor-sound`), so this run took 15.

## Done (verified by tests on Linux)
- `tools/text_pack.py` with `check` and `diff`; `tools/tests/test_text_pack.py`, 27 tests, all pass
  (`python3 -I -m unittest discover -s tools/tests`). `AGENTS.md` layout table and `docs/TRANSLATING.md` ("Checking")
  updated, task 15 ticked. No C++ and no patch changed.
- Inferred only: that the Python decoder equals the C++ one on every input (read side by side, edge cases tested
  against my reading of the C++, not against the C++ itself).

## Verify on Windows
With a pack and an export: `python tools\text_pack.py check Packs\lang\<code>.txt --base <export>`; the count line
(`N system, N text, N port strings`) should equal the game's `[mksm] text pack <code>: <n> strings` log line, and a
clean pack should print `0 error(s)`. Compare any `error:` line with the `[mksm-text]` lines of `logs\run_err.log`.

## Left
- Task 16 (text pack review, possibly `src/text_pack.h`) and 17 (release support; a note commit exists on the base,
  task not ticked). 12-14 wait for a merge.
