# Translating the game

The PC port reads the game's text from a **text pack**: one UTF-8 text file per language in `Packs/lang/`, next to
the `game` folder. Every string you give replaces the disc's. Strings you leave out keep the disc's text.
A string can be any length.

The disc already has five languages: English, French, Italian, German and Spanish. `MKSM_LANGUAGE=fr` (or `en`, `it`,
`de`, `es`) shows one of them without a pack. The port's PC wording replaces the PS2 hardware text (memory card,
console, DUALSHOCK 2) in English only.

Text packs are not part of the repository (`Packs/` is ignored): the game's script is not ours to publish.

## Starting a translation

1. Export the text the game loads, as a template:

   ```
   set MKSM_TEXT_EXPORT=%CD%\Packs\lang\pt-PT.txt
   scripts\run.cmd 40
   ```

   Run it from the repository folder: the path must be absolute. The file is written at boot, before the title
   screen. It holds every string: 89 system messages (`[system]`), 1751 game strings (`[text]`) and the port's own
   strings (`[port]`). Add `MKSM_LANGUAGE=fr` to start from the French text instead of the English.
2. Translate the text after each `=`, and set `language` at the top of the file to the pack's name. Delete the lines
   you do not change if you like.
3. Run with the pack:

   ```
   set MKSM_LANGUAGE=pt-PT
   scripts\run.cmd
   ```

   The log (`logs\run_err.log`) shows `[mksm] text pack pt-PT: <n> strings over the English text`. Problems in the
   file are listed as `[mksm-text]` lines, with the line number.

## The format

```
# A comment.
language = pt-PT
base = en

[system]
48 = A verificar os dados guardados. Não feche o jogo.

[text]
1436 = Um Jogador
1472 = Guardar as opções?

[port]
delete_title = Apagar o jogo guardado?
delete_label = * Apagar
```

- `base` is the disc language the pack goes over: `en`, `fr`, `it`, `de` or `es`. The game then loads that
  language's text, and the pack's strings replace it.
- `<number> = <text>`: the number is the string's place in its table. Keep the numbers as exported.
- Escapes: `\n` is a new line (the original's line breaks are written this way: keep lines about as long), `\s` a
  space at either end of the text (spaces at the ends are otherwise removed), `\\` a backslash, `\xHH` a raw byte of
  the game's encoding.
- Keep `%d` and `%s` as in the original, in the same order: the game fills them in (a slot number, the game's name, a
  size).
- Button glyphs: the font draws `=` as Cross, `~` Triangle, `*` Square and `|` Circle; `{}`, `]`, `$` and `^` are
  other button and direction symbols. Keep them where they are.
- Characters: the game uses one byte a character (Latin-1). Accented letters are written normally, in UTF-8. Curly
  quotes, dashes and `…` become `'`, `"`, `-` and `...`. Other characters become `?`, and the log says where.
- `[port]` strings are the port's own additions, such as the Load Game footer, which is game string 1480 followed
  by `delete_label`.
  The keys and their English text (the export writes them all; `tools/text_pack.py` reads the list from
  `kPortStrings` in `src/mksm_overrides.cpp` when the source is beside it, and has a copy otherwise). The `label_*`
  strings are the front end's menu labels, drawn as words in the game's font (the pictures stay when
  `MKSM_FONT_LABELS=0`), so a pack translates them like any other text; `pc_*` are the PC rows and pages; `*` in
  `delete_label` is the Square glyph:

  | Key | English |
  |---|---|
| `delete_title` | Delete saved game? |
| `delete_label` | * Delete |
| `pc_aspect` | Aspect Ratio |
| `pc_scaling` | Scaling |
| `pc_deinterlace` | Deinterlace |
| `pc_supersampling` | Super-sampling |
| `pc_progressive` | Resolution |
| `pc_skip_movies` | Skip Movies |
| `pc_language` | Language |
| `pc_fill_window` | Fill Window |
| `pc_smooth` | Smooth |
| `pc_sharp` | Sharp |
| `pc_next_start` | %s (next start) |
| `pc_framerate` | Frame Rate Limit |
| `pc_monitor_rate` | Monitor |
| `label_versus` | Versus Mode |
| `label_controller` | Controller |
| `label_audio` | Audio |
| `label_gameplay` | Gameplay |
| `label_mode` | Mode |
| `label_match_time` | Vs Match Time |
| `label_rounds` | Vs Rounds |
| `label_concept_art` | Concept Art |
| `label_character_select` | Character Select |
| `label_level_select` | Level Select |
| `label_pc_settings` | PC Settings |
| `pc_save` | Save |
| `pc_change` | Change |
| `label_quit_game` | Quit Game |
| `quit_title` | Quit the game? |
| `delete_screen_title` | Delete Game |
| `pc_volume` | Volume |

## Checking

Look at each screen in the game: a letter the font does not have shows as a gap or a wrong glyph. Which accented
letters the font has is recorded in `docs/MKSM.md` (text packs).

Before running the game, check the pack with the tool (Python 3, nothing to install):

```
python tools\text_pack.py check Packs\lang\pt-PT.txt --base Packs\lang\en-export.txt
```

`--base` is the template exported from the same disc language (step 1). It reports, with the line number:

- errors (exit code 1): a line without `=`, an unknown section, a string number that is not 0-65535 or is not in the
  base, a character that becomes `?`, an unknown `base`, a `%d` / `%s` sequence that differs from the base's;
- warnings: a letter the font lacks (ã õ Ã Õ « » º ª), an unknown `[port]` key, an id defined twice, a string much
  longer than the base's (it may not fit its box). `--strict` makes warnings fail too.

To update a translation after the game text changed, export a new template and run
`python tools\text_pack.py diff old-template.txt new-template.txt`: it lists the ids that were added, removed or
changed.
