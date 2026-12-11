# The game's sound options in the save file, and what the language word changes (static analysis, 2026-12-11)

Static analysis of the PAL ELF (`game\SLES_535.24`) and of the headers of `game\GAMEDATA.WAD`; nothing was built or run.
**Certain** = read in the disassembly (`tools/ee_disasm.py`, plus a scan for `lui`/offset references and `jal`
callers); **inferred** = deduced, not checked. Addresses are EE addresses. Earlier notes used:
`docs/research/2026-12-10-options-menu.md` (menus), `docs/research/2026-12-10-main-menu-continue.md` (save/load),
`docs/MKSM.md` ("Save data layout"), `src/mksm_overrides.cpp` lines 292-308 (text loaders).

## A. The sound options

### A1. The settings (certain unless marked)

All the game's options live in one 0x660-byte object, the **saved settings** at `0x5C3F80` (RAM). The front end's
Options > Audio page, the pause menu's "Game Options" list and the save file all use this layout:

| Offset in the object | File offset | Type | Meaning | Range, step | Default |
|---|---|---|---|---|---|
| +0x00 | 0x44 | float | brightness | 0.0-1.0, step 0.01 (Video Config page) or 0.1 (pause list) | 0.0 |
| +0x04 | 0x48 | float | music volume | 0.0-1.0, step 0.1, clamped | 0.9 (0x3F666666) |
| +0x08 | 0x4C | float | sound effects volume | same | 0.9 |
| +0x0C | 0x50 | float | speech volume | same | 0.9 |
| +0x10 | 0x54 | u8 | audio output | 0..3, wraps: text ids 0x5CB+v (1483-1486) = Mono, Stereo, Surround, Digital (names from the options note; the order inferred) | 1 = Stereo |
| +0x11 | 0x55 | u8 | rounds (0 = 3 rounds, 1 = 1 round) | 0/1 | 0 |
| +0x12 | 0x56 | u8 | match time (120 / 180 / infinite) | 0..2 | 0 |
| +0x13 | 0x57 | u8 | camera control (0 normal, 1 inverted) | 0/1 | 0 |
| +0x14 | 0x58 | u8 | not used by the menus (zeroed with the three above) | - | 0 |
| +0x18 | 0x5C | u32 | a counter incremented at 0x127350 (not an option) | - | 0 |
| +0x65C | 0x6A0 | u32 | zeroed at start | - | 0 |

Evidence: the defaults are written by `0x12E120(obj)` (calls `0x12E468` brightness = 0, `0x12E478` volume i = 0x3F666666
for i = 0..2, `0x12E498` output = 1, `0x12E4A8` zeroes 4 bytes at +0x11). The volume rows are the first three of the
pause table `0x4C7EF0` (Music Volume 1427, Sound Effects 1428, Speech Volume 1429, Audio Output 1430,
Brightness 1431, Camera Control 1492); Left/Right change a volume by 0.1 clamped to 0..1, the bar shows
`(vol + 0.05) * 10` (11 positions), Square resets to 0.9 / Stereo (options note, sections 3, 4 and 6). Write a volume as
the float32 of k/10 (k = 0..10); other floats work but the bar rounds them.

There is no mono/stereo "sound mode" beyond the audio output byte, and no separate pause-menu copy: the pause list
edits a working copy at `0x5CA850` (same layout) and copies it back on accept.

### A2. Where they are in the save file (certain)

The save file `game\mc0\BESLES-53524\BESLES-53524` (198,876 bytes) is the save buffer (`*0x5D5750`) as is. The loader
`0x1A6BC0` (and the boot check `0x1A6848`, tail at `0x1A6B4C`) copies, with `0x210058(dest, src, n)`:

| Buffer range | To | Size |
|---|---|---|
| `buf+0x04` | `0x5E8580` (header) | 0x40 |
| **`buf+0x44`** | **`0x5C3F80` (the options)** | **0x660** |
| `buf+0x6A4` | `0x5C9010` (world data) | 0xC84 |

and the saver (`0x1A6E4C`, `0x1A7D3C`, `0x1A693C`) copies the other way. So the options are file bytes **0x44 to 0x6A3**
(`tools/save_tool.py` says "options (0x664 bytes)" counting from 0x40; the code says header = 4..0x43, options =
0x44..0x6A3). The stored CRC-32 at offset 0 covers bytes 4 to the end (`0x20CC20`, called with `buf+4`; the port's
`saveDataCrc` and `tools/save_tool.py fix-crc`); recompute it after any edit. Nothing else holds the sound settings.

Note: I found **no code that checks the CRC when loading** (the three callers of `0x20CC20`, at `0x1A697C`, `0x1A6E7C`,
`0x1A7B38`, all store the result; other CRC variants at `0x20CB3C-0x20CD90` have no direct caller, and the card engine
`0x219F78`/`0x218EA0` was not read). Keep writing a valid CRC anyway: the port's own delete code verifies it, and the
save tool's notes say a mismatch is reported as corrupt.

### A3. How the game applies them at boot (certain)

1. First entry to the front end, `0x141648` (game mode 8): `0x1A6298` builds the save buffer and calls `0x1A6848`
   (the boot card check; the port hides its messages), which reads the file and, on success, copies `buf+0x44` into
   `0x5C3F80` (`0x1A6B60`). The test `*(0x5D20E0+0x6A4) != 1` makes this run once.
2. Straight after, `0x129690` (front-end setup) switches on `*(0x52B018)` (the entry mode); mode 0 (`0x12976C`, the
   boot entry, inferred from being the first) does, from `0x5C3F80`: copies it to the per-player copy `0x5D4468`
   (`0x1297C4`), brightness `0x226E00(obj+0)`, audio output `0x37B890(0x757590, byte +0x10)`
   (`0x12982C`), and for i = 0..2 `0x31C390(0x70A978, 0x31C458(0x70A978, i), float +4+4i)` (`0x12984x-0x12986x`), and
   the camera flag to `0x4B23F4` (`0x129884`).
3. `0x31C458(mgr, i)` returns the i-th word of the table at `0x5190A0` (the sound group ids 0x3BD32808, 0x85A21827,
   0x654235B7); `0x31C390(mgr, id, vol)` finds the group with that id in the manager's array (`*0x70A9C8`, 8-byte
   entries `{id, float volume}`) and stores the volume. Music / effects / speech = group index 0 / 1 / 2 (inferred from
   the loop index matching the menu order; not confirmed by naming the groups).
4. Audio output: `0x37B890(obj, v)` calls `0x2706D0` (mono flag: 1 when v == 0) and `0x2718E0` (stores v at `obj+0x14` and
   calls `0x4651A8(0, 0xA0000900 | 0xA0000800 | 0xA0002900, 0)` for v = 0 / 1 / 2-3; inferred: a libsd output/S-PDIF
   mode word). Game init `0x1D3EC0` first sets Stereo (`0x37B890(0x757590, 1)`), then the file value overrides it.
5. The pause menu's accept (`0x1A9578-0x1A9638`) and the front-end Audio page apply the same way, live.

The values are applied once at boot and on each accept; there is no per-frame reapplication. The volume groups feed the
game's software mixer, which commands the IOP sound drivers; whether each group maps to an audible change in the port's
sound unit was not checked.

### A4. With no save file (certain, by reading; the no-file path itself was not run)

The defaults exist before any save: `0x12D5A0(1, 0xFFFF)` is a GCC static-initialisation function (listed in the
constructor table at `0x565A00`, entry `0x12E4D8`; the destructor table is `0x565D30`) that runs
`0x12E120(0x5C3F80)`. So without a file the game runs with volumes 0.9 / 0.9 / 0.9, Stereo, brightness 0, rounds 0,
time 0, camera 0, and the first-boot brightness calibration screen is shown (mode `0x12`). If the player accepts the
"create save data" notice (`MKSM.md` line 1900 shows the reworded text), the saver writes those RAM values into a new
file (`0x1A6E4C`).

**Recommendation for the launcher**: edit an existing save (read, patch four fields, recompute the CRC at 0, write via a
temporary file, keep a backup outside the save folder as `save_tool.py` does). Do not synthesise a new file: the header
`0x5E8580` (a 512-bit table), the world data and the nine empty slots (`0x1A6680`) have a format that is only partly
known. Without a file, the launcher's values would have to go through the port instead (an override that writes
`0x5C3F84..0x5C3F90` after `0x12E120` and before `0x129690`, or the existing `audio.volume` in `settings.ini`, which is
raylib's master volume and independent of the game's three groups).

## B. What the language word changes

### B1. The word and how it is set (certain)

- `0x4E5C08` holds the disc set (0 English, 1 French, 2 Italian, 3 German, 4 Spanish). Setter `0x1E7110(v)`, getter
  `0x1E7120()`; no other reference to the address.
- Boot `0x1D3E68-0x1D3E78`: `0x1E7110(0x227378())`. `pickLanguage 0x227378` maps `sceScfGetLanguage` (1 English,
  2 French, 3 Spanish, 4 German, 5 Italian, others) to 0 / 1 / 4 / 3 / 2 / 0. Two flags, `0x4D9BE4` (forces 3, German)
  and `0x4D9BE8` (forces 0), are static zero and have no writer (a scan found none).
- The port replaces `pickLanguage` (`src/mksm_overrides.cpp:521`, returns `g_forcedLanguage`), so `MKSM_LANGUAGE=fr`
  changes the word itself, and therefore everything in B3.

### B2. The text loaders (certain)

The text is loaded **once, at boot**, by `0x1CFB98` (single caller `0x1D41F0`, in the same init function after
`pickLanguage`). It reads the word (`0x1CFBE0`, the only reader in the text code) and queues two assets through the
asset queue `0x379350(assetId, ..., callback)`; the callbacks `0x1CFDD8` (game text) and `0x1CFFA8` (system messages)
never read the language word.

| Word | Disc set | Game text asset (cb `0x1CFDD8`) | System messages asset (cb `0x1CFFA8`) |
|---|---|---|---|
| 0 (default) | English | 0x2B | 0x2D |
| 1 | French | 0x2C | 0x2E |
| 2 | Italian | 0x29 | 0x30 |
| 3 | German | 0x28 | 0x2F |
| 4 | Spanish | 0x2A | 0x31 |

Format after loading (from the override's comment, `src/mksm_overrides.cpp:292-308`): a count, then per string a key, a
length (with the terminating zero) and the bytes (Latin-1); 1751 game strings, 89 system messages; the loader copies each
into its own allocation. `0x1E7158(id)` returns a string (table `*0x5E3A68`, count at `0x4D7D94`).

### B3. Files per language: there are none on disc (certain), everything is inside the archive

- No file name in the ELF carries a language suffix. The disc has `FILELIST.DIR` (WADCRC.BIN, GAMEDATA.WAD..WAJ and the
  seven movies), `WADCRC.BIN` (7141 CRCs), `GAMEDATA.WAD..WAJ` and `FRONT\MOVIES\` with six `.SFD` files (MIDWAY,
  OPENING, FINAL, END006, END011, ESRB; the path table is at `0x57DE48`, `0x4D3D00`). One file per movie: **the
  movies do not depend on the language** (no per-language variant exists to select).
- `GAMEDATA.WAD` is a `PWF ` archive: header `"PWF "`, then the words 0x8E8C7800, 2, **7141** (the file count, equal to the entries of `WADCRC.BIN`), 0x19000000; the file table starts at
  `0x20` with **8 bytes per file index, entry of asset id N at `0x20 + (N - 0x1E) * 8`** (`0x211AF0`, certain; ids below
  0x1E use another path). In an entry the low 21 bits are the sector number (x 0x800) in the archive `GAMEDATA.WAD` (the
  letter of the archive, WAD..WAJ, is chosen by a field I did not decode). Decoded for the text (inferred field
  meanings, checked only against the magic below): game text DE 0x28 at 0xA9000, IT 0x29 at 0xAE000, ES 0x2A at
  0xB3000, EN 0x2B at 0xB8000, FR 0x2C at 0xBC800; system messages EN 0x2D at 0xC1800, FR 0x2E at 0xC2000, DE 0x2F at
  0xC2800, IT 0x30 at 0xC3000, ES 0x31 at 0xC3800.
- Each asset starts with the magic **`EWDF`**, a u32 (0xFFB3 = 65459 for the English game text, 0x123FF for the French,
  0x2611 for the English system messages: inferred decompressed size), a u32 flags (0x16 / 0x15), a 4-byte value and a
  name ending in `.bin\0`, then a **compressed** payload (the English game text is 37 % printable bytes). The
  decompressor was not identified. Reading the disc text directly therefore needs that codec; I did not find it.

### B4. What else depends on the word (33 call sites of `0x1E7120`)

| Where | What it does with the word | Kind |
|---|---|---|
| `0x1CFBE0` | picks the text assets (B2) | certain |
| `0x12AE9C-0x12B038` (`0x12AE70`) | sets the clip asset ids of the front-end pictures per language (Options clip `0x5C7370`: 0x69-0x6C for languages 1-4; next clip 0x6E/0x6F/0x7A/0x71; English comes from another initialiser). These are the **menu label pictures**, localized inside the clip | certain (options note section 2, frontend-labels) |
| `0x12881C-0x128880` (`0x1287D0`, front-end setup) | loads a full-screen picture, asset 0x3B (EN), 0x3C (FR), 0x3E (IT), 0x3D (DE), 0x3F (ES) through `0x2FB498`; the other branch loads 0x3A. Most likely the **legal screen** before "Press START" (a full-width picture with text; `MKSM.md` 2272) | picture asset certain, "legal screen" inferred |
| `0x12A1C0` | per-language y/x shift of a layout | certain, cosmetic |
| `0x12EC78`, `0x12EC9C`, `0x13060C`, `0x1349F0`, `0x135D20`, `0x135E2C`, `0x1380BC-0x138570` | Load Game, dialog, brightness, Options and Kontent screens: per-language x positions of prompts and values (jump tables per language) | certain, cosmetic |
| `0x1720B4`, `0x1738B4` | per-language x offsets (-6, -8, -0x2F, -0x24, -0x1D; 0 for English) of in-game text lines | certain, cosmetic |
| `0x19CE60` | text scale per language: 0.8 for Italian (2), 0.9 for Spanish (4), else 1.0 (inferred from the constants) | certain, cosmetic |
| `0x1DF2A4`, `0x32ED80` | per-language field of a table entry / text offset | cosmetic, not traced further |
| `0x169DF0`, `0x169E08`, `0x16A338` (`0x16A2F0`), `0x17F228`, `0x17F768` | an index `base + language` into the 12-byte asset table at `0x4E1678`: base from the table `0x4B7918` keyed by the current map number (`*0x5E32C4`: 103 -> 0x14, 196 -> 0x1E, ...), or 0x82 + language. The five assets of a group are 7-8 KB each (e.g. ids 0x315, 0x317, 0x319, 0x318, 0x316 for index 0x14-0x18, in language order EN FR IT DE ES per the table order), loaded by `0x1E4E90` with callback `0x310388` (code in the sound region). Inferred: **per-map, per-language speech/voice banks** (or spoken-line data); not confirmed | inferred |

No language-dependent font was found (inferred: one font; the port notes say the font has á à â ç é ê í ó ô ú ñ ü ß ¿ ¡
and lacks ã õ « » º ª, `MKSM.md` 1866). Subtitles/cutscene captions were not traced (probably game text ids).
Movies have no language path (B3).

### B5. Keeping the game in English and showing another language's text

**Best approach (small, uses only what is certain): wrap `0x1CFB98`.** Install a replacement/wrapper that writes
`N` (the wanted disc language, 1-4) into `0x4E5C08`, calls the original `0x1CFB98` (it only queues the two assets with
ids from the B2 table; the language is read synchronously in that call), then writes the real word back (0 = English).
Leave `pickLanguage` returning 0. Result: the two text assets (and nothing else) come from the chosen language; the
existing text loader callbacks (`0x1CFDD8`, `0x1CFFA8`) already rebuild the asset in memory and apply a text pack, so
no new parser is needed, the pack's `[text]`/`[system]` ids are the table indices. Everything in the B4 table stays
English: label pictures, the legal/boot picture (0x3B), voices, layouts.

Things to handle:
- The wrapper must run before the queue callbacks and the word must be restored before anything else reads it
  (the init function continues straight after `0x1D41F0`; single-threaded at that point).
- `editTextStrings` (`src/mksm_overrides.cpp:~600`) uses `language != 0` to decide the PC wording of English; with
  an English word it would apply the English replacements (match by "expected first words") to French text: they are
  skipped with a log line when the words differ ("unexpected text"), but that logic should take the text language
  (from the pack's `base` or the new setting) instead of the word at `kLanguageAddress` (`:623`, `:676`, `:3555`).
- Layout tweaks (B4: x offsets, text scale) use the English values; long French/German strings may overflow boxes.
  The pack mechanism already allows any string length; fitting is a per-screen matter.
- Pictures with words (menu labels) stay English by design; `tools/menu_labels.py` can draw replacements.

**Overlay from the disc files directly**: needs the `EWDF` codec (not found), the archive letter per asset, and the
sector/size fields (B3). Not recommended while the loader wrapper above gives the same result. If wanted, the flow is:
read entry `0x20 + (id-0x1E)*8` of the archive, seek to the sector, decompress, then parse as in B2 (count, key, length,
bytes) and replace strings by index in the English table before the allocation loop.

## Open items

1. Run-test the A3 values: write 0.3 / 0.9 / 0.5 and Mono into a copy of the save, boot, read back the group volumes
   (`0x70A9C8` entries) and `0x757590+0x14`; confirm the group order and whether the port's sound unit reacts.
2. Check that the card engine (`0x218EA0`, `0x219F78`, `0x21EFB8`) does not verify the CRC on load.
3. Confirm B5 by logging `0x1E7120` readers after a wrapper that sets the word to 1 only around `0x1CFB98`.
4. Identify the `EWDF` compression (decoder called by the asset queue callbacks) if direct disc reads are ever wanted;
   decode the archive-letter field of the PWF entries.
5. Identify what the `0x4E1678` per-language assets are (speech or text) with a trace of `0x1E4E90`.
