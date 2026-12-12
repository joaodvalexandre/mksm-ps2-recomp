# Quality-of-life and enhancement to-do list

Features to add once the room-by-room pass is done, built from the user's own requests. The user fine-tunes the order and the
scope; nothing here is started yet unless the status says so. Movies come last (they are skipped for testing).

Status: **have** = exists (often only as an environment variable), **part** = a piece exists, **new** = nothing yet.
A finished item is ticked and its title crossed out (the user, 2026-12-10).

## 1. Graphics menu (first, the user's priority)

Inside the game's own Options menu: resolution, quality, HD textures on or off. One settings file next to the game
keeps the choices; the environment variables stay as overrides for testing.

- [ ] **Settings menu in the game** (also reachable from the Select pause menu) - part (2026-12-10).
  Decided (the user, 2026-12-10): native, inside the game's own menus, in its font, so that a text pack translates
  every word. Done: the pause menu's Game Options has eight PC rows after the game's six (scrolling six-row window);
  the main menu's Options has a fourth row "PC Settings" opening a page of the same rows in the game's own Gameplay-page layout (its animations, value boxes, side bar
  and selection marks; four rows at a time); both
  apply every row live except the language, which waits for the next start (super-sampling, progressive and skip
  movies live since 2026-12-11, `patches/0077`); Accept (pause list) or Square ("Save", the
  page; Cross steps a value forward there) keeps the values in `settings.ini` beside the game folder
  (`src/z_settings.cpp`), Back or Triangle ("Cancel") restores them. The front end's label
  pictures are drawn in the font too (`MKSM_FONT_LABELS`, below). The F2 overlay (`src/z_settings_menu.cpp`,
  `patches/0076`) stays as a fallback with the volume row. A volume row in the native pages is built (2026-12-10, not
  yet checked on screen). Next: the language live; the Select pause menu entry (OpenShao's root rows design).
- [x] ~~**Menu labels in the font**~~ (2026-12-10): every label picture of the front end (main menu, Options and its
  pages, Kontent, the select screens' and Load Game's titles) is hidden and its word drawn in the game's font with
  the pictures' glow, at the picture's place and fade; words are the disc's strings where it has them, port strings
  (`label_*`) otherwise. New menu entries need no pictures. Disc languages other than English keep their pictures
  unless a text pack is loaded.
- [ ] **Resolution / render scale** - part (2026-12-11, v0.1.1): Resolution 1x/2x (`display.resolution`,
  `patches/0083`): 2x is a 1280x448 picture still woven from the two fields, without the old progressive option's
  jumps (docs/research/2026-12-11-resolution.md). More than 2x needs work inside paraLLEl-GS (its scanout doubling
  is fixed).
- [ ] **Quality** - part. Super-sampling (`PS2X_GS_SSAA` 1/2/4/8/16), the window filter (`MKSM_FILTER`); the weave
  is always on (the user, 2026-12-11). Anisotropic filtering: new (paraLLEl-GS samples like the GS; would need a change there).
- [ ] **HD textures on/off** - part (2026-12-12: step 1 of 8, the PCSX2 name probe, `patches/0084`, built and unit-tested, not yet run in the game; `docs/MKSM.md`). PCSX2-format replacement packs (`Packs/replacements`, never committed): hash the
  textures as PCSX2 does and substitute at upload in the GS backend. Decided 2026-12-10 (the user): a toggle Classic /
  HD, not HD only; the game detects a pack placed in the project (the pack's zip, or its folder) and only then enables
  the toggle (HD by default when found; greyed out, Classic, without one). Downloading a pack is offered by the launcher
  only, never by the game itself. The Start screen's frame fixes (corners, bars, joints) apply to both.
- [x] ~~**V-Sync and frame-rate limit**~~ (2026-12-10) - done: a row "Frame Rate Limit" (the pause menu's PC rows, the
  main menu's PC Settings page, the F2 overlay; `display.framerate`, `MKSM_FRAMERATE`): 60 (the default: one window
  frame per vertical blank of the game, with vertical sync, section 2), 120, 240 or Monitor (every refresh, vertical
  sync). A limit above the monitor's refresh rate draws without vertical sync (may tear). The game runs at 60 and 100 %
  speed with every choice (measured in a level, walking and fighting); the higher limits draw its pictures more often.
- [x] ~~**Widescreen and ultrawide, 4:3 default**~~ (2026-12-10) - done: the Aspect ratio row (4:3, 16:10, 16:9, 21:9,
  Fill window; `display.aspect`, `MKSM_ASPECT`), F4 steps through them, F11 or the Fullscreen row
  (`display.fullscreen`, `MKSM_FULLSCREEN`) fills the monitor. The 3D view widens; every 2D screen keeps its 4:3
  shape (`MKSM_WIDE_2D=stretch` stretches it instead): pictures such as the boot's legal text and the loading screen
  in the middle, the menus' rows and logo at their 4:3 distance from the left edge, details on the right, dialogs
  whole in the middle, backgrounds stretched whole, the brightness frame joined, the Options value boxes in place,
  the character select's characters together in the middle (Versus too). The HUD keeps each player's part at its
  edge; in Ko-op the two bars stretch to meet in the middle. Checked on screenshots at 16:9 (fullscreen 1920x1080)
  and at the maximized window's shape. 2026-12-10/11: the boss bar keeps its place apart from the player's; the
  in-level Start screen (map, stats, moves) is stretched to fit with its corners in shape and its tabs at the left,
  its frame pieces meeting at their edges. Still open: the Moves page's middle joints (`docs/MKSM.md`, 2026-12-10/11).
- [ ] Direct3D 12 - not planned (Vulkan through paraLLEl-GS; a CPU fallback exists).

## 2. Frame rate

Tools for this phase (2026-12-10): `MKSM_FRAME_INFO=1` draws a frame panel (game flips and window presents, timed on
the host: `patches/0079`), removed when the section is done. The window title is now "WuShi Recomp" alone.

- [x] ~~**Output above 60 fps (up to 240) with the simulation at 60 Hz**~~ - decided (2026-12-10): dropped. Frame
  generation from the pictures (GPU block matching, frames at any phase between the game's last two) was built and
  ran at 143 fps on a 144 Hz monitor with the game at 60, but the user saw many glitches (the menus, the blinking
  "Press Start", in the levels); true interpolation in the game would take months. Replaced by the game's own 60
  frames paced on the monitor (next item). `docs/MKSM.md` has the details.
- [x] ~~**Even pacing of the 60 frames on high-refresh monitors**~~ (2026-12-10, the user's choice) - done: the window
  draws once per vertical blank of the game, with vertical sync and no frame cap (`patches/0080`; `MKSM_PACING=timer`
  keeps raylib's 60 Hz timer). Smooth on a variable-refresh (FreeSync, G-Sync) or 120 Hz monitor; on a fixed 144 Hz
  one frames last two or three refreshes, without tearing.

## 3. Controls

- [ ] **Remappable controller, keyboard and mouse** (primary and alternate key per action) - new; the keyboard
  mapping is upstream's fixed one. A controls page in the settings menu and the settings file.
- [ ] **Mouse in the game's menus** (added 2026-12-09, the user's request) - new. Pointer hover highlights an entry,
  left click accepts, right click goes back, wheel scrolls lists (Load Game, Kontent). The menus are tables of
  {text id, handler} driven by pad state, so the simplest route is to map the pointer to the same inputs the pad
  gives: find each menu's entry rectangles (from the draw calls or the tables), move the cursor index on hover and
  inject cross/circle on click. Needs the window-to-game coordinate mapping (aspect, letterbox, `MKSM_ASPECT`), a
  visible pointer only while the mouse moves, and care that the mouse never fights the pad or keyboard.
- [ ] **Controller prompts that follow the controller in use** (added 2026-12-09, the user's request) - new. The
  game draws PlayStation button icons (cross, circle, square, triangle, L1/R1...) in its HUD, menus and tutorials.
  Detect the active device (raylib/GLFW gamepad name or SDL mapping: DualShock/DualSense, Xbox, Nintendo Switch,
  generic, keyboard) and switch the icon set as the player changes device, as modern games do. Needs: the icons
  found in the game's textures (a texture replacement at upload in the GS backend, section 1, keyed by hash, or the
  game's own font/sprite sheet), art for each family (drawn by us, never copied from a vendor), and the text
  prompts ("Press X") that are in the text tables (a text pack per family, or placeholders expanded at draw time).
  Beware the Nintendo layout: the A/B and X/Y positions are swapped relative to Xbox, so the prompt must follow
  the physical position of the button the game reads, not the letter. The mapping of the pad to PS2 buttons stays
  as in the remapping item above.
- [ ] **Enhanced Camera** (solo play): angle hold, camera speed, smoothed tracking; **recenter** on L3 or the key
  below Esc, rebindable as "Recenter Camera" - new.
- [ ] **Mouse camera** - new; needs the game's camera (MKSMHook's free camera knows it on the US release; PAL
  addresses are its US ones moved, the code 0x2D0 higher).
- [ ] **Local Ko-op with two controllers, or keyboard and mouse plus a controller** - part: the game has Ko-op; the
  second pad port of the runtime needs checking and a mapping.

## 4. Game modes and content

- [ ] **Online mode** (added 2026-12-09, the user's request) - new, research first, large. The PS2 game has no
  online play, so everything is new. Ko-op (two players, same campaign) is the natural first target, Versus
  second. Two designs to weigh: (a) **input-sync / rollback**: both machines run the whole game and exchange only
  pad inputs (as PCSX2-based netplay and GGPO do); needs a deterministic simulation (the game's fixed step per
  frame helps; the RNG, the threads of the runtime, the IOP thread and the GS/VIF worker threads must not change
  the result) and savestates of the EE, VU and IOP RAM for the rollback; (b) **host-client**: one machine runs the
  game and streams the picture and sound (latency, bandwidth, no determinism needed). Also needed: NAT traversal
  or relays, lobby and invite codes (a Steam or Discord integration could carry them), desync detection with
  checksums of RAM per frame, and a spectator-free first version limited to friends. Step one: measure whether two
  instances fed identical inputs stay identical for minutes (determinism test), which decides between (a) and (b).
- [ ] **Eight-fighter campaign selection** (single player and Ko-op, from the unlocks) - new; the character select
  table (MKSMHook's select.c has the US side). Suggested rules: unlocking Sub-Zero in the campaign adds Baraka and
  Kitana, unlocking Scorpion adds Johnny Cage and Reptile; red koins unlock single Versus fighters; on a locked
  fighter, the accept button tells how to unlock it. The pause menu's Moves page lists each extra fighter's basic
  attacks, specials, throws, combos and Fatality (reference only: no XP upgrades or video previews; long text scaled
  to fit). With every player on an extra fighter, the Multality and Brutality coins grow the Fatality meter and
  clearing the encounter opens the gate; in mixed Ko-op the story fighter does the finisher first.
- [ ] **Nine-level Survival Mode** (single player or Ko-op, shared difficulty) - new; the survival maps exist in the
  room table (area 5: Survival 2 to 32). Game Mode > Survival Mode, single player or Ko-op, a fighter from
  the unlocked Versus ones, then the difficulty; the framed rules are confirmed inside Level 1. It starts locked: a
  secret found in Story Mode and a save unlock it for every save.
- [ ] **Difficulties Easy, Normal, Hard and Monk** - part (the game's own levels; Monk is new), always offered
  when starting a campaign or Survival.
- [ ] **Enhancements menu** (main menu, and in the Select pause menu just below the settings): dialogue restoration,
  cinematic bars, Enhanced Camera - new.
- [ ] **Optional cinematic bars** - new.
- [ ] **Ten pages of save slots** - new; the game shows one page of nine slots in one save directory.
- [x] ~~**Saved games kept loaded**~~ (added 2026-12-10, the user's request) - done another way: the card answers at once
  here, the time went into the checks' waits for the console's card (10 and 20 vertical blanks before each step, 60
  frames of box). Those are skipped: Load Game's check takes 15 ms (was 0.85 s, the menu stood still), the boot's
  0.05 s (was 0.7 s). Keeping the file in memory would gain nothing visible.
- [x] ~~**Continue**~~ (added 2026-12-10, the user's request) - done. A first entry on the main menu that loads the most
  recently played save (the newest written) straight into its level. The user's layout: the whole menu moves down
  one row and Continue goes above Single Player; with no save to continue it is greyed out, as Load Game is when
  there is no save data. Load Game stays for the others. Research: `docs/research/2026-12-10-main-menu-continue.md`.
  Done (2026-12-10): the row, the moved rows and side bar, the star on it; Cross loads the last loaded or saved slot
  (`continue.txt` beside `settings.ini`), else the one-player save with the most play time. Verified: it loaded saved
  game 2 into Wu Shi Map 06. Reworked the same day (the user's notes): Cross on Continue runs the Load row's steps
  itself (card read, select animation, Load background) with the cursor left on Continue, never on Load Game; the
  close animation shows Continue; while it is highlighted, the saved game's character, area and progress follow it,
  smaller ("KUNG LAO  GORO'S LAIR  7%", as the Load Game list shows them). Verified with saves (loads saved game 2) and without (greyed,
  skipped by Up and Down).
- [x] ~~**Load Game with no saved game**~~ (added 2026-12-10, the user's request) - done. Deleting the last saved game
  on Load Game goes back to the main menu; Load Game is greyed and skipped by the cursor while no slot is used (the
  game itself never greys it: it opens an empty list), and the cursor comes back on Single Player. Verified: both
  saves deleted in a row, back on the menu with Single Player highlighted.
- [x] ~~**Quit Game on the main menu**~~ (added 2026-12-10, the user's request) - done. A last row under Kontent
  (port string `label_quit_game`, translatable), the side bar's lower half two steps down; Down from Kontent and Up
  from Continue (or from Single Player without Continue) reach it, Down from it goes to Continue; Cross opens a No/Yes
  box "Quit the game?" (the delete box with its own title; No chosen), Yes closes the game, No or Triangle goes back to
  Quit Game. The menu stays drawn under the box. Verified: the navigation both ways, No, Triangle and Yes.
- [x] ~~**The main menu starts on Continue**~~ (added 2026-12-10, the user's request) - done. At the boot, from the
  title screen or after a game, when a saved game can be continued; Single Player otherwise. Back from one of its
  own screens the menu keeps the row it left.
- [x] ~~**A shorter screen title over the delete box**~~ (added 2026-12-10, the user's request) - done: while the
  delete box is up, the title at the top of the screen reads "Delete Game" (port string `delete_screen_title`); the
  box keeps "Delete saved game?".
- [ ] **Restored missing and unused dialogue** (original recordings only, optional) - new, research (sound banks,
  triggers).
- [ ] **Photo Mode** in the campaign and Survival, solo and Ko-op (not in Versus or Fatality scenes) - new. From the
  Select pause menu: left stick moves, right stick turns, triggers zoom, two buttons raise and lower; accept takes a
  photo, one button hides the controls, back returns to the pause menu; an options page (filter, intensity,
  vignette, tilt, quality, camera range, Reset Defaults). Photos as PNG in Pictures\<game>; **F12 screenshot** at any
  time to the same folder. Free camera as above; PNG saving exists outside the game (`scripts/screenshot.ps1`).
- [ ] Debug and cheat options (the user's MKSMHook features: free camera, enemy spawner, game modes, freeze) - part:
  `MKSM_DEBUG_MENU=1` opens the game's debug menu (map select, god mode, warp, reload).

## 5. Audio and language

- [ ] **Mono, stereo and discrete 5.1** - part (stereo 48 kHz). 5.1 would decode the game's matrix surround, if it
  has one.
- [x] ~~**Text packs (translations)**~~ - have (2026-12-09). `MKSM_LANGUAGE=<code>` reads `Packs/lang/<code>.txt`, a
  UTF-8 file of `<number> = <text>` lines over one of the disc's sets; strings can be any length; `MKSM_TEXT_EXPORT`
  writes the complete template. How-to for translators: [`docs/TRANSLATING.md`](TRANSLATING.md). Into the settings
  menu and the launcher later (a language list).
- [ ] **Disc languages** - part: the PAL disc has English, French, Italian, German and Spanish text, picked by the
  system language; `MKSM_LANGUAGE=fr|it|de|es` shows one. The PC wording (no memory card or PS2 text) covers
  English only: the other four need their own (as text packs over their base).
- [ ] **Portuguese translation, pt-PT** - new. A **new language added to the game**, not a replacement of
  English: English stays, and Portuguese appears as one more choice beside the disc's languages (the language list of the
  settings menu and the launcher). Built as a text pack `Packs/lang/pt-PT.txt` that uses the English text as its base
  (European Portuguese spelling and terms: "guardar", "ecrã", "comando"). What a glyph test showed (2026-12-09):
  - the font has á à â ç é ê í ó ô ú (and ñ ü ß ¿ ¡), but **not ã and õ** (nor « » º ª): they draw as a plain "A".
    Needs the two letters added to the font (an A and an O with the tilde of its Ñ), or a texture pack;
  - long strings are fine (the dialogs wrap them), but the Load Game footer has fixed places: a longer "Select"
    runs into "Accept";
  - **the main menu and the Kontent menu labels are pictures**, not text ("Versus Mode", "Concept Art",
    "Suffering Z Demo" are in neither text table nor the ELF): translating them needs texture replacement (section 1).
- [ ] **Text packs for the other disc languages** - the PC wording (no memory card or PS2 text) in French, Italian,
  German and Spanish, as packs over their own base.
- [ ] **Language choice in the settings menu** - a list of the disc languages and the packs found in `Packs/lang`.
- [ ] **Separate text and voice languages** - new; voice language from the disc's sets, independent of the text.

## 6. Game versions

- [ ] **Any release of the game: US, EU (PAL) and Japanese** (the user's request) - new. The port is built for the
  PAL disc (`SLES-53524`); the US release (`SLUS-21087`) and the Japanese one (to check first that a Japanese PS2
  release exists, and its serial) would each need their own recompiler
  configuration (`config/recomp.toml`: function list, entry points, stubs), their own addresses in the override
  module (every hook checks the words it expects, so a table per release), their own VU program images
  (`config/vu1_images.txt`, `vu0_images.txt`), and their save name (`BESLES-53524` for the PAL one). The build would
  detect the release from `SYSTEM.CNF` / the ELF name. Known help: MKSMHook (ermaccer) has US addresses, and the PAL
  code sits 0x2D0 higher in places. To decide: one runner per release, or one runner with all three compiled in.
  `tools/mc_import.py --as` already converts a US save.
- [ ] **Every PS2 version of the game, if possible** (the user's request) - new, research first. Beyond the three
  regions: reprints (Greatest Hits, Platinum), other European or Australian discs, and demo discs (magazine demos
  of the first level), each a different ELF. The port would identify the ELF by a hash rather than its name, say
  plainly when a version is not supported yet, and share everything that is the same code at other addresses
  (reprints are often the same build: then they need nothing new). Step one: a list of the known PS2 releases with
  their serials and ELF builds (cloud task 17 starts it). The Xbox version is a different platform, out of scope.

## 7. Distribution

- [ ] **Discord Rich Presence** - new, in two steps. Talks to the local Discord client over its IPC pipe (no network
  of its own, nothing happens when Discord is not running), from a host thread, never from the game thread. Needs a
  Discord application (its ID, name and icon come from the Discord developer portal).
  - [ ] **First, simple:** "Playing Mortal Kombat: Shaolin Monks" with the game's icon and the time played, set once at start.
  - [ ] **Later, detailed:** the area and room being played (the room manager at 0x5E32C0 holds the current map; the room table at 0x4E1260 has its name, as Map Select shows it), the fighter, the mode (Story, Ko-op, Versus,
    Survival); updated a few times a minute at most; a switch in the settings menu.
- [x] ~~**Launcher with "Add to Steam"**~~ (added 2026-12-09, the user's request) - done (2026-12-11): the launcher's
  Steam page adds "Mortal Kombat: Shaolin Monks" to the signed-in account with pictures made from the HD pack,
  closing and reopening Steam when it runs; tried by the user on their library (docs/MKSM.md). The description below
  was the plan. A small launcher window (or a
  first-run page) with a button that adds the game to the player's Steam library as a non-Steam game, complete
  with artwork. How: write the entry into Steam's per-user `userdata/<id>/config/shortcuts.vdf` (a binary VDF:
  app name, exe, start dir, launch options, tags; the app id is a CRC of exe and name), ask the user to close or
  restart Steam since it rewrites the file, and copy the images into `userdata/<id>/config/grid/` named by app id:
  `<id>p.png` (portrait capsule 600x900), `<id>.png` (wide capsule/banner 920x430), `<id>_hero.png` (1920x620),
  `<id>_logo.png` (transparent logo), `<id>_icon.png`. The artwork must be our own (a banner and logo made for the
  port; never extracted from the game or copied from the publisher). Back up `shortcuts.vdf` before writing, work
  from the Steam folder found in the registry, handle several Steam users, and offer the Steam Deck / controller
  layout (the game should start in Big Picture without the console window). The tool could also live as a script
  first (`tools/add_to_steam.py`, testable on synthetic VDF files on Linux).
- [ ] **Save manager in the launcher** (added 2026-12-11, the user's request; later) - new. The game keeps more than
  the gameplay saves: one file holds the nine saved games and another part (or file) the settings, the unlockables
  and the rest of the profile (the world data and header table, docs/research/2026-12-11-sound-options-and-language.md
  A4). A manager page that shows both: each saved game (character, progress, as the Continue row reads them), the
  settings and unlockables apart, with back up, restore, delete and copy per part, built on `tools/save_tool.py`'s
  knowledge (CRC, slots) and the launcher's Saves page. Find first where the settings and unlockables live (the same
  `BESLES-53524` file or another in `game\mc0`).
- [ ] **Launcher** (languages, mods, automatic updates) - part (2026-12-11): `launcher/` (docs/MKSM.md, 2026-12-11) has
  Play, the settings pages, the first-run install from the disc image, the saves page (list, delete, back up, restore,
  import from a PCSX2 card), Add to Steam and the update check; second round (2026-12-11): the game's sound settings,
  Classic mode, the text-only language, the games folder, a single exe, updates of the changed files only, installing
  mods, the HD pack download (from `joaodvalexandre/mksm-mods`), compact pages; third round (2026-12-11): the releases
  (the exe and a launcher-only package of the files, range downloads, a release checksum, v0.1.0 published); still to
  do: the HD toggle (with the game's support), MKSMHook. Started first on 2026-12-11 (the user), not last. Mods start with the texture packs; a
  settings-recovery path ("Restore defaults" for the video settings) is worth having. The HD texture pack's download
  lives here (the user, 2026-12-10), never in the game: the game only detects a pack already placed (section 1).
  Scope asked for on 2026-12-10 (the user): check for updates (and install them), configure the graphics (aspect,
  fullscreen, frame-rate limit, resolution and quality once done) and the other settings (`settings.ini`: sound,
  language, PC text, Continue row, ...), manage the saves (list, back up, restore, delete, import from a PCSX2 card:
  `tools/save_tool.py` and `tools/mc_import.py` already do the work), the HD pack (download, enable), and integrate
  ermaccer's MKSMHook mod (credited in the README; `Packs/MKSMHook.elf` is the user's copy, never committed): find how
  its features can run in the recompiled game (its hooks patch the PS2 game's code, so they would become overrides
  or a loader of its patches), and turn it on or off from the launcher. Merges with the "Add to Steam" item above.
- [ ] Movies - last (`MKSM_SKIP_MOVIES=0` plays them, not working yet).
