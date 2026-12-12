# Settings file review (cloud, 2026-12-12)

Scope: `src/settings_ini.h` (table, parser, writer; shared with the launcher), `src/z_settings.cpp` (load before
`main()`, `save()`), `src/settings_file.h`. No game and no Windows were needed for the pure part.

## What is tested now
`tools/tests/settings_ini_test.cpp` (plain C++17, `g++ -std=c++17 -I src tools/tests/settings_ini_test.cpp`; 105
checks, all pass on Linux). `settings_ini.h` had no Windows dependency already, so no split was needed and no
source changed. `launcher/tests` covers the same header with a few cases; the new test adds the table's invariants
(unique `section.name` keys), CRLF, a BOM, spaces inside values, a missing final newline, duplicate keys (last wins),
sections trimmed, empty values falling back to the default, `=` inside a value, unknown keys and sections, writer
output (every setting once, its comment, its variable, LF only) and a stable round trip.

`save()` and `load()` in `z_settings.cpp` use `_wfopen`, `_putenv_s` and `__wargv`: not built on Linux, so the
write-through-a-temporary-file path is only read, not run (the launcher's `Settings::save` test checks the same
pattern on Windows).

## Behavior pinned down (not changed)
- Comments and blank lines are dropped on read and the whole file is rewritten from the table on `save()`: a user's
  own comments, unknown keys and the order of lines are lost at the next save.
- Section and key names are case sensitive (`[Display]` is reported as unknown keys and ignored).
- A `#` after a value is part of the value (`language=de # note` reads `de # note`).
- A key before any section is `.name`, reported unknown.
- An empty value reads as the default.
- Unknown keys are listed once in the log (`[mksm] settings: unknown setting ...`) and skipped.

## Findings (decisions for the owner, nothing fixed)
1. **Two writers, whole-file rewrite.** The game's `save()` writes its in-memory map, read at start. A launcher
   change made while the game runs (or the game's menu change while the launcher is open) is overwritten by the
   other side's next save. Fix if wanted: re-read the file inside `save()` and merge only the changed keys.
2. **UTF-16 file.** A file saved by Notepad as "Unicode" starts with FF FE and parses as garbage: no setting is read
   and no message says why (only a BOM of UTF-8 is handled). A one-line warning when the content has NUL bytes would
   do.
3. **Environment applied once.** `load()` sets the variable of each non-default value at start; changing a setting in
   the menu later updates `value()` but not the variable the rest of the port already read, so most settings need a
   restart (as the menu presumably states). Not a bug, noted.
4. **No fsync before rename.** After a power cut the file may be empty on some file systems; the old file is then
   replaced by an empty one, which reads as all defaults. Low risk.
