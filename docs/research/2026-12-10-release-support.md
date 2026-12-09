# Release support: what is PAL-specific in the port, and a design for other releases

Cloud task 17 (run of 2026-12-09, branch `cloud/2026-12-09-release-support`). Research only: no code changed, nothing
run. "Certain" means read in this repository's files; "inferred" means reasoned from them; "public" means read on
the web page named, with a confidence.

## 1. What is tied to the PAL ELF (`SLES_535.24`)

### 1.1 Registration and build

| Where | What | Release-specific? |
|---|---|---|
| `src/mksm_overrides.cpp` last line | `PS2_REGISTER_GAME_OVERRIDE("... (SLES-53524)", "SLES_535.24", 0x0011C038u, ...)`: the runtime applies the module when the ELF is named `SLES_535.24` with entry point `0x11C038` | yes: name and entry. A US ELF is `SLUS_210.87` (inferred from the disc naming scheme, not read) |
| `scripts/common.ps1` | `$GameElfName = 'SLES_535.24'`; `Get-GameElf` accepts `$env:MKSM_ELF` | yes (default only) |
| `scripts/build.ps1`, `run.ps1` | take the ELF from `Get-GameElf`, fill `@ELF@`/`@MAP@`/`@OUT@` in `config/recomp.toml`, pass `-DVU1GEN_ELF=<elf>` | no addresses; one ELF per build tree |
| `config/recomp.toml` (3,226 lines, 1,661 `@0x` entries) | stubs, entry points (`mksm_cdvd_callback@0x385BD8`, `mksm_kernel_init_tail@0x487890`, `mksm_mpeg_delete@0x468B50`...), skip lists, jump tables (`[[jump_tables.table]]`), mmio | yes, every address. Hand edits are annotated, which helps a port to another ELF |
| the save name | `kSaveDirectoryName = "BESLES-53524"` (`mksm_overrides.cpp`, save section); `tools/mc_import.py --as` | yes: a US disc saves as `BASLUS-21087` |
| Generated code | the whole recompiled library | yes, one per ELF |

### 1.2 Override module, grouped by feature (all in `src/mksm_overrides.cpp`)

Every hook checks the words it expects (a `firstWord` check), so on a wrong ELF a hook refuses to install instead of
corrupting; the data-table hooks check expected values too (`configureDebugMenu`). Items marked (data) are static
data or globals, not code.

| Feature | Addresses (PAL) | Notes |
|---|---|---|
| sbrk / heap | `0x4807F0` sbrk (first word `0x27BDFFC0`, status word `0x40116000` at +0x14); (data) break `0x564294`, `_impure_ptr` `0x563A7C` | newlib code, same shape on any release |
| runtime guest area, private heap | `setPrivateGuestHeap(0xA0000, 0x100000)`, `setRuntimeGuestArea(0x20000, 0x54000, 0xA0000)` | depends only on the ELF loading at `0x100000` and nothing below; true of every release if the load address is the same |
| movies | `0x26FEA8` step (first word `0x27BDFF20`); player object +0x1EC stop flag | Sofdec player code |
| text packs | loaders `0x1CFFA8` (system) and `0x1CFDD8` (game) with first words; per loader the text table pointers/counts `0x513BFC`/`0x4D7D98` and `0x5E3A68`/`0x4D7D94`; end addresses `0x1D0120`, `0x1CFFA8`; (data) disc language `0x4E5C08`; `0x227378` pick-language (first words `0x27BDFFF0`,`0xFFBF0000`); the text replacements (kSystemTextReplacements, kGameTextReplacements) are by string id/content | the five disc language sets (en, fr, it, de, es) are a PAL fact; the US disc has English only (public, section 3), so there `pickLanguage` may not exist or has one set. Text ids may differ per release |
| save deletion (Load Game) | (data) save buffer pointer `0x5D5750`, file size `0x308DC` (= 198,876), 9 slots; hooks `0x12F728..0x12F9D0` (first word `0x27BDFFA0`), `0x1306B0..0x130F70` (`0x27BDFF30`), `0x12E760..0x12E970` (`0x3C02004E`); screens (data) `0x5CA388`, `0x5CA3C8`; text ids 1438, 1480 | the save layout is the same on a US save (a US card save loads under the PAL name, `docs/MKSM.md` 2026-12-07 "Saves from PCSX2"), so structure is shared, addresses are not |
| scene / room | `0x23CB98`, `0x23CA20` parent walks (first word `0x27BDFFA0`), (data) scene slots `0x668A20`; room manager `0x5E32C0`, room table `0x4E1260`; trace-only `0x4F4EE0`, `0x4F531C` | diagnostics and a guard; off by default |
| threads / sync | `0x47FF20`, `0x47FF40` CreateThread/StartThread wrappers; `0x24D050` SyncV wrapper | libc/kernel wrappers |
| debug menu | pause table `0x4C72C8` (Continue text 0x1A4, handler `0x1AA9C0`); debug handler `0x1AB150`; menu data `0x4C7690` | MKSMHook's US values: table `0x4C6FD8`, handler `0x1AAE80`. So the code offset PAL minus US is `0x2D0` (`0x1AB150 - 0x1AAE80`), but the **data** offset is `0x2F0` (`0x4C72C8 - 0x4C6FD8`): the "0x2D0 higher" rule does not hold for data. Do not shift all addresses by one constant |
| aspect / widescreen | (data) `0x4F4E08` aspect scale; `0x36FB20` widescreen test (first word `0x27BDFFE0`); projection setup `0x236D70`, `0x24A178` | |
| NTSC mode | (data) PAL flag `0x4E5CAC`; store at `0x2132E0` (word `0xAFC25CAC`); resume after `0x2132E4`; function `0x476C38` | the PAL disc stores 1 in the flag at boot; the US build presumably stores 0, so on US this feature is a no-op (inferred) |
| guest code range for tracing | `kCodeStart 0x100000`, `kCodeEnd 0x5B2294` | `kCodeEnd` is the PAL text end |
| watches, profile, call trace | by address from the environment | none built in |

`src/trace_gs_dump.cpp`, `src/z_discord_presence.cpp`: no ELF addresses (read: the grep for addresses of 5 or more
hex digits finds none in these files, nor in `vu0_runtime.cpp` / `vu1_runtime.cpp`).

### 1.3 VU programs

`config/vu1_images.txt` (6 images: `small` `0x49BAE0`, `front` `0x49BB70`, `game` `0x49E6F0`, `cut` `0x4A2370`,
`gametail` `0x49FBC0`; header says the uploader is EE `0x23E0A0`, also `0x22B2D8`, `0x23FD1C`) and
`config/vu0_images.txt` hold **ELF addresses and a 64-bit FNV-1a hash of the 16 KB image**. The runtime
(`vu1_runtime.cpp`, `vu0_runtime.cpp`) selects translated code by comparing the micro memory to the hash, so it
carries no address. Important detail from the file's own comment: an image is the program's own code **followed by
whatever comes next in the ELF** (the uploader always sends 16 KB). So the hash of a program covers the bytes after
it, which differ between releases even when the microcode is identical (inferred): the US ELF will need its own
`vu*_images.txt` (new addresses, new hashes), and `vu1gen` refuses an ELF whose image has another hash, which is the
right behavior (it fails loudly). A sturdier approach: hash only the `pairs` own-code region too, so one program
shared by several releases has one entry (to decide; the current runtime compares all 16 KB).

## 2. Design: a per-release table

1. **Identify the release at start by content, not by name.** The module is registered for a name and an entry
   point; the runtime's `PS2_REGISTER_GAME_OVERRIDE` takes one name. Registering one module per release name is
   possible (`SLES_535.24`, `SLUS_210.87`, ...) but renamed or extracted ELFs (`MKSM_ELF`) break it. Better: register
   once for all known names, then compute a hash of the ELF's code (or read `SYSTEM.CNF`'s `BOOT2` line next to it)
   and pick the table; refuse with a clear message, "release not supported yet: <hash>", when unknown.
2. **A struct of addresses per release**, filled once and used everywhere the `constexpr` addresses are now:
   `struct ReleaseAddresses { uint32_t sbrk, heapBreak, impurePtr, movieStep, textLoaders[2]{...}, languageAddr,
   pickLanguage, saveBufferPtr, saveFileSize, saveHooks[3], loadScreen, confirmDialog, parentWalk[2], sceneSlots,
   threadWrappers[2], syncVWrapper, debugMenu{...}, aspectScale, widescreenTest, palFlag{...}, roomManager,
   roomTable, codeEnd; const char *saveName; ... }`. The first-word checks stay in the table beside each address, so
   a mistaken US address fails the check instead of patching the wrong function. A feature whose entry is zero is
   skipped with one log line (for example the language selector on a one-language release).
3. **Build selection** (`scripts/build.ps1`): pick the configuration directory from the ELF: `config/<release>/
   recomp.toml`, `vu1_images.txt`, `vu0_images.txt`, with `<release>` from `MKSM_RELEASE` or detected by hashing the
   ELF against a `config/releases.txt` (name, hash, serial). The generated code and the runner are per release:
   build trees `out\build-quick-<release>`. **One runner per release** is the simpler choice (the generated code is
   about the whole game; compiling three copies into one binary would triple the build and the size, for no
   benefit when each disc has its own ELF). The override module and everything else can be shared: only the address
   table and the three config files differ, so the table could be a generated header chosen by a CMake variable.
4. **Save name** from the table (`BESLES-53524`, `BASLUS-21087`); `tools/mc_import.py --as` already converts.
5. **How a table is produced for a new ELF**: `tools/ee_disasm.py` with the names of the PAL table, searching each
   hook's first words and its data neighbours; for the PAL/US pair, function bodies match by instruction pattern,
   with the PAL code `0x2D0` higher in places (certain for the debug handler; not a global constant, see 1.2, and
   it was a measure of two functions only).

### What the US release needs, from the notes
- MKSMHook (ermaccer) has US addresses (debug menu, free camera, game modes, spawner; `docs/QOL.md`, `docs/MKSM.md`
  2026-12-07). They give anchor points for the pairs: debug table `0x4C6FD8` / handler `0x1AAE80` (US).
- The US recompiler configuration (functions, entry points, stubs, jump tables) must be regenerated and hand
  edits (`mksm_*` entry points, the stub list, the merged function ranges, `missing_targets.py`) redone: the work of
  the PAL port's first weeks. `tools/missing_targets.py` and `return_targets.py` help.
- The US disc has English text only and no language selector (public), the PAL flag store differs, and the
  text packs would have separate template exports per release (text ids may differ): `docs/TRANSLATING.md` should
  say a pack's `base` names the release (inferred need).
- The NTSC build is the original: `configureVideoMode` finds nothing to change.

## 3. Releases of the game (public sources)

Confidence: **high** = two independent pages agree; **medium** = one page; **low** = inference or unverified.

| Region | Serial | Edition | Date (sources disagree) | Languages | Build | Confidence |
|---|---|---|---|---|---|---|
| NTSC-U (USA, Canada) | `SLUS-21087` | standard | 19 Sep 2005 ([PSXDataCenter](https://psxdatacenter.com/psx2/games2/SLUS-21087.html), [Wikipedia](https://en.wikipedia.org/wiki/Mortal_Kombat:_Shaolin_Monks)); 16 Sep 2005 ([PCSX2 Wiki](https://wiki.pcsx2.net/Mortal_Kombat:_Shaolin_Monks), VGChartz) | English | the build this port's notes call "US" (MKSMHook, the PCSX2 saves `BASLUS-21087`); PCSX2 Wiki CRC `455DD546` | serial high; date low |
| NTSC-U | `SLUS-21087GH` | Greatest Hits, 2006 | year only ([VGCollect](https://vgcollect.com/item/45436), PCSX2 Wiki) | English | unknown whether the ELF equals the original. Same barcode `031719269198` as the original per VGCollect/PSXDC (a reprint with the same barcode sticker); PCSX2 Wiki lists it as a serial of the same game entry. Reprints are usually the same build (inferred), **a hash comparison is needed** | serial medium; "same build" low |
| PAL Europe | `SLES-53524` | standard, multi-5 (en, fr, de, it, es), 50 Hz only | 20 Sep 2005 ([PSXDC](https://psxdatacenter.com/psx2/games2/SLES-53524.html)); 30 Sep 2005 (PCSX2 Wiki, Wikipedia, [CDRomance](https://cdromance.org/ps2-iso/mortal-kombat-shaolin-monks-europe/)); 5 Oct 2005 (VGChartz) | five | this port; PCSX2 Wiki CRC `3D02E0BF` | serial high; date low |
| PAL Germany | `SLES-53525` | listed by PSXDC as the German serial; PCSX2 Wiki lists German for both PAL serials and English for 53525 | n/a | German + English per the wiki | different ELF very likely (a different language set), possibly the same code with other data; unknown | serial medium (one page lists it twice); contents low |
| PAL Australia | not found | PCSX2 Wiki: "2005 (Australia)"; Wikipedia cites a PALGN Australian release list; VGChartz has Australian box art | n/a | English likely | **inferred**: Australian discs are normally `SLES-53524` (PAL) reboxed; no distinct serial found | low |
| Japan | none found | no page read lists a Japanese release (Wikipedia: NA and PAL only; VGChartz Japan slot empty, 0.00m) | n/a | n/a | n/a | medium that none exists (absence in several general databases; not checked in Japanese sources: MobyGames and Redump pages could not be read here) |
| Korea | none found | not mentioned on any page read | n/a | n/a | n/a | low (not searched in Korean sources) |
| Demo discs | none found | the game contains a demo of *The Suffering: Ties That Bind* (an in-game extra, Wikipedia), but no demo disc of the game itself was found; magazine cover discs were not searched thoroughly | n/a | n/a | n/a | low |
| Platinum / Essentials / Classics | none found | only the NA Greatest Hits label turned up | n/a | n/a | n/a | low |

Not on the PS2 and out of scope: the Xbox version (`docs/QOL.md`: OpenShao covers it).

Pages that could not be read from here (so nothing from them): Redump (`redump.org/disc/3191`, redirect loop),
MobyGames releases page, GameFAQs release data, CDRomance USA page, GameHacking.org. They are the places to look for
Redump hashes, other serials and the executable names; the Windows session (or the owner) can open them.

## 4. What to verify (needs the owner or Windows)
1. Executable names: confirm the US ELF is `SLUS_210.87` and the PAL German disc's name from the disc images (none
   here).
2. Hash the three ELFs the owner can dump or find (PAL, US, Greatest Hits, German) and compare: same hash means no
   work for that release. A script is simple: `python -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" <elf>`.
3. Redump's entries (serials, "disc version", edition strings) for the dates and the Australian/German questions.
4. The US text language selector and the PAL flag store (`0x2132E0` equivalent), by disassembling the US ELF.
5. The first step of an implementation: put the `constexpr` addresses behind a table with PAL as the only entry and
   confirm byte-identical behavior (the same logs, a boot to the menu), before adding a second release.
