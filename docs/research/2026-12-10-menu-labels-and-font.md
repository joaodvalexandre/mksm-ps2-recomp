# Menu labels and the font: pictures, samples and HD versions (2026-12-10)

Goal (user, 2026-12-10): menu labels that can be translated and new menu entries in the same lettering, made with
the game's font or a font built from its samples; and a better-quality (upscaled) font.

## What the game draws

- **Menu labels are pictures.** A GS capture of the main menu (`MKSM_GS_DUMP`, vertical blanks 1980-1986 after the
  scripted start) draws each label ("Single Player", "Ko-op", "Versus Mode", "Load Game", "Options", "Kontent") as its
  own texture: 128x64 or 256x64 PSMT8, one quad each (batches 48-53: x 88.8, rows 14 field lines apart, alpha 38 for
  the dim entries and 127 for the selected one). The Options pages' rows (Music Volume, Brightness, Camera Control,
  Vs Rounds...) and the gold page titles (Options, Load Game, Kontent, Audio) are pictures too.
- **The text font** is one 256x256 PSMT8 texture (the autosave notice, vertical blanks 330-333: batch 8, TBP 0x3DE4,
  CBP 0x3EE4, 180 primitives in triangle strips): capitals, small capitals (the lower-case codes), digits,
  punctuation, the accented letters (no ã õ « » º ª, as found with the text packs) and the pad button icons. It is the
  same typeface as the labels: chiseled Roman small capitals with flared serifs.

## The HD pack (`Packs/replacements`, the user's, never committed)

PCSX2's replacement format: `<texture hash>-<palette hash>-<format>.png`, where the last field is PSM | TW << 6 |
TH << 10 (`00001a13` = 256x64 PSMT8, `000019d3` = 128x64, `00002213` = 256x256). The pictures are 4x (1024x256 for a
256x64 label) and keep the GS's alpha (128 is opaque): a silver label's letters are white at alpha about 117 with a
dark red-brown shadow (66, 36, 30) at about 44; the gold ones are (255, 208, 0) at 128 with a black shadow.

- 44 label-sized pictures: 27 labels with known text (main menu, Options rows, Kontent entries, the gold titles), the
  rest pieces of the menu frame.
- The font: `b643c293854b83a2-942c949cc21bab48-00002213.png` (1024x1024; found by correlating the captured 256x256
  font with every 256x256 picture of the pack: 0.92 against 0.09 for the next). An AI-style upscale: usable, a little
  soft, the rough edges kept.

## `tools/menu_labels.py`

Cuts the letters out of the pack's labels whose texts are known (pieces of bright ink between columns, touching
letters split at the column of least ink, each letter taken from a label where it stood alone if possible, aligned on
each label's median letter bottom), and composes new labels from them, silver or gold, in the game's texture sizes
(4x, or `--native`). Letters the samples lack come from Cinzel (OFL; `Packs/fonts/Cinzel.ttf`, not committed), drawn
with the samples' colour and alpha row by row and the same shadow.

- Samples: 36 silver letters (capitals 2 A B C D E G K L M O P R S T V, small capitals a c d e f g h i l m n o p r s t
  u v y and -), 16 gold. Missing in silver: capitals F H I J N Q U W X Y Z, small capitals b j k q w x z, digits but
  2, accents: from Cinzel.
- Checked by eye (`compare`): rebuilt "Speech Volume", "Sound Effects", "Versus Mode", "Mode" and the gold "Audio",
  "Kontent", "Load Game", "Options" match the originals closely; "PC Config", "Display", "Widescreen", "Language",
  "Super-sampling", "Window Mode", "Frame Rate", "HD Textures", and pt-PT "Ecrã Inteiro", "Jogo Rápido" (fallback
  W F H x Q J ã á) blend in. Known flaw: a little extra space after a fallback Q (its tail counts in its width).

## What is needed to show them in the game

- **At the game's resolution, without an HD system**: a new or translated label is a 256x64 or 128x64 PSMT8 picture;
  it can be put where the game loads its label (quantized to that label's palette) once the Options menu's assets are
  known (`docs/research/2026-12-10-options-menu.md`, in progress).
- **In HD (the pack's labels and font, new labels at 4x)**: needs texture replacement in the GPU backend, matching
  PCSX2's texture and palette hashes so that existing packs work (`docs/QOL.md` section 1, "HD textures"). paraLLEl-GS
  samples textures from the emulated GS memory; how a higher-resolution picture can stand in for a texture there is
  the open question.
