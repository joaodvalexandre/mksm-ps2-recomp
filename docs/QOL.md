# Quality-of-life and enhancement to-do list

Features to add once the room-by-room pass is done, modelled on the list of the Xbox recompilation
[OpenShao](https://github.com/OAleex/OpenShao) and on the user's own requests. The user fine-tunes the order and the
scope; nothing here is started yet unless the status says so. Movies come last (they are skipped for testing).

Status: **have** = exists (often only as an environment variable), **part** = a piece exists, **new** = nothing yet.

## 1. Graphics menu (first, the user's priority)

Inside the game's own Options menu: resolution, quality, HD textures on or off. One settings file next to the game
keeps the choices; the environment variables stay as overrides for testing.

- [ ] **Settings menu in the game** (OpenShao: "Konfigure Recompilation", also from the Select pause menu) - new.
  The game's menus are tables of {text id, handler} (the pause menu at 0x4C72C8, the debug menu at 0x4C7520): an
  entry can be added or repointed from the override module. New entries need new strings (the game's text table) or
  a menu drawn by the port. To decide: the game's own menu style, or an overlay (the runtime already has an ImGui
  debug panel, F1).
- [ ] **Resolution / render scale** - part. `PS2X_GS_SSAA=4 PS2X_GS_PROGRESSIVE=1` gives 2x (1280x896) at 60 fps in
  the first level; check the occasional 3-pixel vertical jump (field parity); look at more than 2x (paraLLEl-GS's
  high-resolution scanout is 2x; beyond needs work in the backend).
- [ ] **Quality** - part. Super-sampling (`PS2X_GS_SSAA` 1/2/4/8/16), the window filter (`MKSM_FILTER`), weave on or
  off (`MKSM_DEINTERLACE`). Anisotropic filtering: new (paraLLEl-GS samples like the GS; would need a change there).
- [ ] **HD textures on/off** - new. PCSX2-format replacement packs (`Packs/replacements`, never committed): hash the
  textures as PCSX2 does and substitute at upload in the GS backend.
- [ ] **V-Sync** - new. The window presents with `SetTargetFPS(60)` and no vsync, apart from the emulated 59.94 Hz;
  a vsync option (and frame pacing, postponed earlier) belongs here.
- [ ] **Widescreen and ultrawide, 4:3 default** - have (`MKSM_ASPECT=16:9`, any `w:h`, `window`): into the menu;
  check the HUD and the 2D screens at wide ratios.
- [ ] Direct3D 12 - not planned (Vulkan through paraLLEl-GS; a CPU fallback exists).

## 2. Frame rate

- [ ] **Output above 60 fps (up to 240) with the simulation at 60 Hz** - new, research. The game runs one fixed step
  per frame (no delta time; `docs/MKSM.md`, 2026-12-07): more frames shown means interpolating between game frames
  (positions and camera) or frame generation. Menus stay at 60.

## 3. Controls

- [ ] **Remappable controller, keyboard and mouse** (primary and alternate key per action) - new; the keyboard
  mapping is upstream's fixed one. A controls page in the settings menu and the settings file.
- [ ] **Enhanced Camera** (solo play): angle hold, camera speed, smoothed tracking; **recenter** on L3 or the key
  below Esc, rebindable as "Recenter Camera" - new.
- [ ] **Mouse camera** - new; needs the game's camera (MKSMHook's free camera knows it on the US release; PAL
  addresses are its US ones moved, the code 0x2D0 higher).
- [ ] **Local Ko-op with two controllers, or keyboard and mouse plus a controller** - part: the game has Ko-op; the
  second pad port of the runtime needs checking and a mapping.

## 4. Game modes and content

- [ ] **Eight-fighter campaign selection** (single player and Ko-op, from the unlocks) - new; the character select
  table (MKSMHook's select.c has the US side). OpenShao's rules: unlocking Sub-Zero in the campaign adds Baraka and
  Kitana, unlocking Scorpion adds Johnny Cage and Reptile; red koins unlock single Versus fighters; on a locked
  fighter, the accept button tells how to unlock it. The pause menu's Moves page lists each extra fighter's basic
  attacks, specials, throws, combos and Fatality (reference only: no XP upgrades or video previews; long text scaled
  to fit). With every player on an extra fighter, the Multality and Brutality coins grow the Fatality meter and
  clearing the encounter opens the gate; in mixed Ko-op the story fighter does the finisher first.
- [ ] **Nine-level Survival Mode** (single player or Ko-op, shared difficulty) - new; the survival maps exist in the
  room table (area 5: Survival 2 to 32). OpenShao: Game Mode > Survival Mode, single player or Ko-op, a fighter from
  the unlocked Versus ones, then the difficulty; the framed rules are confirmed inside Level 1. It starts locked: a
  secret found in Story Mode and a save unlock it for every save.
- [ ] **Difficulties Easy, Normal, Hard and Monk** - part (the game's own levels; Monk is OpenShao's), always offered
  when starting a campaign or Survival.
- [ ] **Enhancements menu** (main menu, and in the Select pause menu just below the settings): dialogue restoration,
  cinematic bars, Enhanced Camera - new.
- [ ] **Optional cinematic bars** - new.
- [ ] **Ten pages of save slots** - new; the game shows one page of nine slots in one save directory.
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
- [ ] **Separate text and voice languages** - new; the PAL disc has several languages; a fan translation as a
  language pack would follow the mods system.

## 6. Distribution

- [ ] **Discord Rich Presence** - new, in two steps. Talks to the local Discord client over its IPC pipe (no network
  of its own, nothing happens when Discord is not running), from a host thread, never from the game thread. Needs a
  Discord application (its ID, name and icon come from the Discord developer portal).
  - [ ] **First, simple:** "Playing Mortal Kombat: Shaolin Monks" with the game's icon and the time played, set once
    at start.
  - [ ] **Later, detailed:** the area and room being played (the room manager at 0x5E32C0 holds the current map; the
    room table at 0x4E1260 has its name, as Map Select shows it), the fighter, the mode (Story, Ko-op, Versus,
    Survival); updated a few times a minute at most; a switch in the settings menu.
- [ ] **Launcher** (languages, mods, automatic updates) - new; last. Mods start with the texture packs; a
  settings-recovery path (OpenShao's "Files > Video > Restore") is worth copying.
- [ ] Movies - last (`MKSM_SKIP_MOVIES=0` plays them, not working yet).
