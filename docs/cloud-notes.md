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

# Cloud notes - 2026-12-09, task 14 (second-monitor sound, research)

Branch `cloud/2026-12-09-second-monitor-sound`, from `origin/vu1-native`. Tasks 12 (`cloud/2026-12-09-save-tool`) and
13 (`cloud/2026-12-09-resume-wrap`, patch 0075) were done earlier today on unmerged branches, so this run took 14.

## Done (read from the code; nothing run)
- `docs/research/2026-12-09-second-monitor-sound.md`: what is certain, six candidates ranked, a four-run test table.
- Task 14 ticked, `docs/MKSM.md` section added. No code, no patch, so no tests were needed or run.

## Verify on Windows
Run the intro four times with `MKSM_TRACE_AUDIO=1 MKSM_AUDIO_WAV=logs\mix.wav` (movies on): A `MKSM_VOLUME=10` primary
monitor; B `MKSM_MONITOR=2` no volume; C both (the failing case); D `MKSM_MONITOR=2` with Windows' default output on the
primary's device. Look at the `[mksm-audio]` line (`mixed=` 240000 per 5 s is full rate; `drained by the device` or
`host clock`), the `spu2:` holds, the window title FPS, and whether `mix.wav` has music. How to read each outcome is in
the note's last table.

## Left
- The runs above. If the frame rate on monitor 2 is low, the next step is the EE's feed to the movie/menu streams.
- Tasks 15, 16, 17 are still open; 12 and 13 wait for a merge.

# Cloud notes - 2026-12-09, task 17 (release support, research)

Branch `cloud/2026-12-09-release-support`, from `origin/vu1-native`. Tasks 12-16 were done earlier today on unmerged
branches (`cloud/2026-12-09-save-tool`, `-resume-wrap`, `-second-monitor-sound`, `-text-pack-checker`,
`-text-pack-review`), so this run took 17, the only open one.

## Done (read from the code and public web pages; nothing built or run, no tests needed: only docs changed)
- `docs/research/2026-12-10-release-support.md`: PAL-specific items by feature, a per-release table design, and the list
  of releases with a confidence for each. Task 17 ticked, `docs/MKSM.md` section added.

## Inferred / unverified
- The US ELF name `SLUS_210.87`; that the Greatest Hits and Australian discs are the same build as the standard ones;
  that the US build does not set the PAL flag. No Japanese release was found, but Redump, MobyGames and GameFAQs
  could not be read from here.

## Verify on Windows
1. Hash each disc's ELF you can get (PAL, US, Greatest Hits): `certutil -hashfile SLUS_210.87 SHA256`; equal hashes
   mean the reprint needs nothing.
2. Check Redump (`redump.org/disc/3191` and the US entries) for serials, disc versions and dates.
3. Compare the debug-menu addresses in the note (`0x4C6FD8`/`0x1AAE80` US vs `0x4C72C8`/`0x1AB150` PAL) against a US ELF
   with `tools/ee_disasm.py`.

## Left
- Nothing else open in `docs/CLOUD_TASKS.md`; 12-16 wait for a merge. Next real step: the address table with PAL as its
  only entry (needs a Windows build).

# Cloud notes - 2026-12-09, task 13 (resume entries, `patches/0075`)

Branch `cloud/2026-12-09-resume-wrap`, from `origin/vu1-native`. Task 12 (save tool) was already done on the
unmerged branch `cloud/2026-12-09-save-tool` (see its notes), so this run took task 13.

## Done (verified by tests on Linux: ps2x_tests 538/538, the three IOP suites pass)
- `PS2Recomp::replaceFunctionWithResumes(start, end, wrapper, &original)` (runtime patch `0075`, marked `// MKSM:`),
  with a scheduler test that suspends a wrapped function and checks the resume goes through the wrapper.
- The patch applies after patches 0001-0074 with `git apply --ignore-whitespace`.

## Not done / needs Windows
- `src/mksm_overrides.cpp` still uses its own `installGuestHook`. To switch (needs a build and a run with the game):
  replace its loop with `hook.address`/`end` -> `runtime.replaceFunctionWithResumes(hook.address, hook.end,
  wrapper, &hook.original) > 0`, keeping the `firstWord` check. Behavior should be identical.
- Verify: `scripts\build.cmd -Tests` then the ps2x_tests output contains "replaceFunctionWithResumes wraps a
  suspended function's resume entry too ... [Passed]"; after the switch, Square on the Load Game screen still opens
  "Delete saved game?" and deletes (log "saved game N deleted").
- Not covered: a second wrapper over an already wrapped function (stacks, since the owner is then the first wrapper).

# Cloud notes - 2026-12-09, task 16 (text pack review)

Branch `cloud/2026-12-09-text-pack-review`, from `origin/vu1-native`. Earlier today's branches (save tool,
resume-wrap, second-monitor-sound, text-pack-checker: tasks 12-15) are still unmerged; this run took 16.

## Done
- `src/text_pack.h`: the text pack parser moved out of `src/mksm_overrides.cpp` unchanged (verified by reading a diff
  of the bodies). `tools/tests/text_pack_test.cpp`: 51 checks pass on Linux. Task 16 ticked, review in
  `docs/research/2026-12-09-text-pack-review.md` (8 findings, none fixed: they are pinned as QUIRK tests).
- Verified by test: parsing, escapes, UTF-8 to Latin-1, round trip, BOM/CRLF, error messages. Inferred only: that
  `mksm_overrides.cpp` still compiles (cannot build it here).

## Verify on Windows
1. `scripts\build.cmd` must compile (the header is picked up with the other `src` files: `.cpp` and `.h`).
2. Run with `MKSM_LANGUAGE=<code>`: `logs\run_err.log` shows `[mksm] text pack <code>: N strings over the ... text`
   as before. `MKSM_TEXT_EXPORT=<file>` must give a file byte-identical to one exported before this change.
3. On Linux: `g++ -std=c++17 -I src tools/tests/text_pack_test.cpp -o /tmp/t && /tmp/t` -> `51 checks, 0 failures`.

## Left
- Optional small fixes from the review (findings 1-5, 6): warn on unknown port keys, duplicates, `\x00`, invalid
  UTF-8, UTF-16 files. Task 17 (release support research) still open; 12-15 wait for a merge.
