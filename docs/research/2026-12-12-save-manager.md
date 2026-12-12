# The launcher's save manager (design, 2026-12-12, cloud)

Task 27 of `docs/CLOUD_TASKS.md`; `docs/QOL.md` section 7. Sources: `tools/save_tool.py`, `launcher/src/saves.*`
and its page in `launcher/src/main.cpp`, `tools/mc_import.py`, `docs/MKSM.md` ("Save data layout", the Load Game
and Delete sections), `docs/research/2026-12-11-sound-options-and-language.md` (A2, A4),
`docs/research/2026-12-10-main-menu-continue.md` (sections 3 and the unlock lists). Nothing here was run against
the game or a real save; the tests use synthetic files.

## 1. What the save holds and where

One file, `game\mc0\BESLES-53524\BESLES-53524` (a US save is `BASLUS-21087`, read by the PAL game under its own
name), 198,876 bytes, little endian. It is the game's save buffer (`*0x5D5750`) as it is.

| File range | Size | What | RAM copy | Status |
|---|---|---|---|---|
| 0x0000-0x0003 | 4 | CRC-32 of bytes 4 to the end (reflected, initial value 0, no final xor; game `0x20CC20`) | none | certain (test against a bitwise copy of the game's routine) |
| 0x0004-0x0043 | 0x40 | header: a 512-bit table | `0x5E8580` | certain that it is copied; meaning unknown |
| 0x0044-0x06A3 | 0x660 | options: volumes (+0x48, +0x4C, +0x50 as floats), output (+0x54), brightness, camera, rounds, time | `0x5C3F80` | certain from the loader `0x1A6BC0`; only the sound fields are mapped |
| 0x06A4-0x1327 | 0xC84 | "world data": the unlock lists are rebuilt from it after a card read (`0x13AB20`, `0x13ABF0`, `0x13ACC8`, `0x13AD88` through `0x1C20C8` and friends) | `0x5C9010` | certain that it is copied and read by the unlock lists; layout unknown |
| 0x1328-0x30867 | 9 x 0x5430 | the saved games | per slot `0x1DA850(i)` | certain |
| 0x30868-0x308DB | 4 | trailing bytes (0x1328 + 9 x 0x5430 + 4 = 198,876) | | certain; use unknown |

(`tools/save_tool.py` used to call 0x40-0x6A3 "options (0x664 bytes)"; the loader copies 0x4 to 0x43 to the header and
0x44 to 0x6A3 to the options. The new `parts` command uses the loader's ranges.)

A saved game (0x5430 bytes): +0x84 is 1 when used; an empty one is zeros with -1 at +0xD8 (`0x1A6680`); +0x88 is the
Ko-op flag; +0xC8 the room (map number); +0xCC the character (0 Liu Kang, 1 Kung Lao, text `0x67C + n`); +0xDC the
Progress percent of the Load Game screen (checked on two saves, 3 and 7); the player records start at +0x4BA0 (0x60
each: +4 experience, +0x18 maximum health, +0x40 fatality level); the upgrade levels at +0x1C4 and +0x1E0 (28 words
each); the positions at +0x4BC0 and +0x4C20. "Time" and "Level name" on the Load Game screen: the time's offset is
not decoded; the level name comes from the room table in the executable (`saves::roomNames`, already on the page).
A saved game is **self-contained**: `0x1DAA18` copies the whole record into the current-game block and nothing else
is needed (a Ko-op test save made by copying slot 2 over slot 3 loaded and played, `docs/MKSM.md`, the Ko-op test save). That is what
makes "copy a saved game" safe.

### Where the unlocks live (not known; how to find out)

The character select reads `0x5D8580` (masks `0x4D9B18`); the unlock lists at `0x5D5150` and following are rebuilt
from the world data `0x5C9010` right after the card read, so the **unlocks are in the world data (file 0x6A4-0x1327)
or in the header table (0x04-0x43)**, or in the slots (a per-game unlock count). Inferred, not proven. A Windows
probe, no game code needed:

1. back up the save (`python tools\save_tool.py backup <save>`) and copy it to `a.sav` (outside the card folder);
2. unlock something in the game (Kontent items, a character through play), save, copy the save to `b.sav`;
3. `python tools\save_tool.py diff a.sav b.sav`.

The command lists each changed byte range with its part (header, options, world, slot n +offset) and the first 16
bytes before and after. Two or three such diffs (one unlock each) show whether the unlocks are bits in the world
data, and their layout. Until that is done the page must not offer "reset the unlocks" (see 3).

## 2. What the page shows (the Saves page, `launcher/src/main.cpp`)

Already there (2026-12-11): the nine slots (character, Ko-op, room name, progress, experience), delete, back up,
restore from the backup list, import from a PCSX2 card, the sound settings. To add, in this order:

1. **Parts of the file**: three lines under the slots: "Header", "Options", "World data (unlocks)", each with its
   state (the checksum of the part, "empty" when all zero) so a user sending a bug report can say "the unlocks
   changed". Read-only. (`save_tool.py parts` prints the same.)
2. **Copy a saved game** (this change, `saves::copySlot`): to another slot of the same save, with a No/Yes question
   when the target is used. Also between saves: from a backup file (a restore of one saved game, not the whole
   file; the rest of the current save is kept) and from an imported card's save (the user picks which of its saved
   games to bring in, instead of replacing the whole file as the import does now).
3. **Export one saved game** to a `.mksmslot` file (the 0x5430 bytes) and import it back into any slot: the way to
   hand a save to a friend. Not written yet; the same checks as `copySlot` (size, used flag), it is a plain slot
   record.
4. **Reset the options**: only the sound part already known (`saves::Sound{}`, the game's defaults 0.9, 0.9, 0.9,
   Stereo; the page has "defaults" for it). A whole-block reset is not offered: the game's defaults for the other
   fields are set by `0x12E120` (brightness 0, rounds 0, time 0, camera 0) but the block's other bytes are unmapped
   and a zero fill would differ from the defaults.
5. **Reset the unlocks**: after the probe above, only if the unlocks are a separate, mapped field (bits or a list in
   the world data). Writing zero over the whole 0xC84 bytes is **not** safe to promise: it may also hold progress
   the game needs (inferred: it is read by the unlock lists, which suggests it is only unlocks, but nothing proves
   it). Offer it only with a mapped layout and a test on a real save kept by the owner.

## 3. What every action must keep safe

- **The CRC**: write bytes 4 to the end, then the CRC (as `deleteSlot`, `writeSound`, `copySlot` do); the game's own
  load code was found not to check it (sound note, A2), but the port's delete code and `save_tool.py verify` do and
  a mismatch is reported as corrupt.
- **A backup before every write**, in `saves\backups`, **never a file beside the save**: any other file in the
  save's folder makes the game report "The save data may be corrupt" at boot (`docs/MKSM.md`, test aids of the Ko-op work). The backup is
  taken only when the write will happen (a refusal makes none; the tests check it).
- **Write through a temporary file renamed over the save** (`writeBytes`); the temporary lives beside the save for
  the moment of the rename and is removed on failure; the game must not be running (the error says so).
- **Size check first**: refuse a file that is not 198,876 bytes (a backup of another game, a card file, a partial
  copy). Restoring a backup backs up the current file first.
- **Ask before destroying**: delete, restore, overwriting a used slot and the resets are confirmed; copy to an empty
  slot and export are not.
- **Never touch the file while the game runs**: the game keeps the buffer in RAM and writes the whole file on its
  next save, so an edit made while it runs is lost (and a write mid-save may be torn). The launcher should disable
  the write buttons while the game's process is running (not done; Windows side).
- **Saves are the user's own files**: never committed, never uploaded; tests use synthetic buffers only.

## 4. Import from a PCSX2 card (`tools/mc_import.py`, `saves::readCard`, `importFolder`)

The same logic exists in both: PS2 card file system (superblock, 512-byte pages with 16 bytes of ECC when the image
length is a multiple of 528, 2-page clusters, FAT through the indirect list, 512-byte directory entries); the
directory renamed to `BESLES-53524` with the file that bears its name (a US save). The page shows the card's
folders of this game and replaces the whole save after a backup. Improvement listed in 2 (choose one saved game).
A US save and the PAL game: both builds share the layout (the same slot size and the same room table index), the
rooms' names come from the PAL executable; unchecked here.

## 5. Done in this run, and what is left

Done and tested on Linux (`g++` on `launcher/tests/launcher_tests.cpp` with `launcher/src/*.cpp` minus the Windows
files: 154 checks, 0 failed; `python3 -I -m unittest discover -s tools/tests`: 53 tests):

- `saves::copySlot` (launcher, `saves.h/.cpp`) with tests in `launcher_tests.cpp` (within a save and into another
  save, the rest kept, CRC, backup only when written, refusals).
- `tools/save_tool.py`: `copy-slot`, `parts`, `diff` with tests.

Left: the page's buttons (Windows, ImGui), export/import of one saved game, the unlock probe (needs the game), a
guard while the game runs, the Time column (offset unknown).
