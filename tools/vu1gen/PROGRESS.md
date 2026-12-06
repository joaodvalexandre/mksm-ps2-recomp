# vu1gen: state of the work

Ahead-of-time translation of the game's VU1 programs to C++ (branch `vu1-native`). The design brief and the studies
it rests on are outside the repository, in `D:/Projects/Recomps/vu1-study/` (`DESIGN.md` first). This file says
what exists, how to build and run it, what was measured and what comes next. Keep it current: it and the commits are
all a successor has.

Rules that are easy to break: nothing derived from the game goes into the repository (listings, generated sources,
captures: they go to the build tree); the main repository tree `D:/Projects/Recomps/mksm-ps2-recomp` and the
PS2Recomp tree `D:/Projects/Recomps/ps2recomp-pgs` are read only; never run `scripts/build.cmd`, `scripts/run.cmd`
or the game from here.

## State (2026-11-12): done and running in the game: exact on every launch checked, 83 times the interpreter's speed

| Piece | State |
|---|---|
| development build (own tree, oracle compiled as in the quick profile) | works |
| `config/vu1_images.txt` and its parser | done |
| decoder and usage tables | done; equal to `vudis.py` on the four images and to the interpreter's own decoder on 97.5 million pairs |
| runtime interface (`vu1n_api.h`, `vu1n.h`, `vu1n_runtime.cpp`) | done; `kick` equal to the interpreter's transfer on 20,000 random packets and on the 731,100 XGKICKs of the captures |
| `vu1difftest`, oracle side | done: 30,000 captured launches replayed; sanity, `execute` against `resume`, comparison machinery, bench, pair coverage, packets read at the XGKICK |
| control flow and timing exploration (`src/vu_flow.*`, port of `vutiming.py`) | done; its counts equal the study's timing table (below) |
| emitter (`src/vu_emit.*`) and reference arithmetic (`runtime/vu1n.h`, `VU1N_MATH_REFERENCE`) | done: **30,000 of 30,000 captured launches translated and compared, 0 mismatches**; every entry of the three programs handled |
| build integration (`VU1GEN_ELF`: vu1gen runs in the build, the generated library is linked into `vu1difftest`) | done |
| fast SSE arithmetic (stage 3, `vu1n.h` default build) and one function per entry | done: 0 mismatches on the captures, 0 in 600 million fuzzed lanes against the reference; 83 times faster than the interpreter on the captures (below) |
| synthetic launches (`difftest/synthetic.*`, `vu1difftest --synthetic`) | done: 60,000 launches, 0 mismatches; reachable pairs executed 927 / 1,873 / 1,616 of 1,388 / 1,930 / 1,924 (captures: 50 / 664 / 795) |
| glue in the override module (`src/vu1_runtime.cpp`) and the game's build (`scripts/build.ps1`) | done: the game runs the translation; `MKSM_VU1=verify`, 346,246 launches in the game, 0 differ ("In the game" below) |
| review of the translation against the interpreter's sources (four reviewers) | done: no wrong result found; its notes are closed or listed under "Documented differences" |
| VU0 (`config/vu0_images.txt`, `vu1gen --vu0-images`, `Vu0nProgram` / `vu0nRun`, `vu1difftest --vu0`) | done offline on 2026-12-06: all 16 VCALLMS entries translated, 4.6 million synthetic launches compared, 0 mismatches ("VU0" below); glue not yet written |

## Layout

| Path | What |
|---|---|
| `config/vu1_images.txt` | the four images: ELF address, hash, own pairs, MSCAL entries, subroutine (indirect jump) targets |
| `config/vu0_images.txt` | the VU0 image: its pieces (micro address, ELF address, bytes), hash, code pairs, VCALLMS entries ("VU0" below) |
| `tools/vu1gen/src/vu_decode.*` | decoder and usage tables, a port of `vudis.py` checked against the interpreter's sources |
| `tools/vu1gen/src/images.*` | parser of `config/vu1_images.txt`, ELF segment reader, the image hash |
| `tools/vu1gen/src/listing.*` | the two text listings of an image (the self-test compares them with `vudis.py`) |
| `tools/vu1gen/src/vu_flow.*` | control flow and timing exploration: launch starts, per-pair timing classes, refusals, handled entries |
| `tools/vu1gen/src/vu_emit.*` | emission of `vu1n_<image>.cpp` and `vu1n_table.cpp` |
| `tools/vu1gen/src/main.cpp` | `vu1gen` |
| `tools/vu1gen/runtime/vu1n_api.h` | the interface of the translated programs: `Vu1nStatus`, `Vu1nHost` (packet arena, `kick`), `Vu1nProgram`, `vu1nRun` |
| `tools/vu1gen/runtime/vu1n.h` | what generated code includes: the interface, `kVu1nMxcsr`, `Vu1nRegs`, the reference arithmetic, memory and ring helpers |
| `tools/vu1gen/runtime/vu1n_runtime.cpp` | the packet walk of XGKICK, `vu1nRun` with the MXCSR guard, `vu1nFindProgram` |
| `tools/vu1gen/difftest/captures.*` | reader of `logs/vu1cap/launches_<hash>.bin` |
| `tools/vu1gen/difftest/oracle.*` | upstream's interpreter on a `PS2Memory` + `GS` fixture, PATH1 packets to a memory callback, the three ways to enter it |
| `tools/vu1gen/difftest/launch.*` | `LaunchResult`, the comparison of two results, `prepareLaunch` |
| `tools/vu1gen/difftest/checks.*` | `--decode-check` and `--kick-check` |
| `tools/vu1gen/difftest/vu1difftest.cpp` | the passes over the captures and the reports |
| `tools/vu1gen/difftest/no_programs.cpp` | empty `vu1nPrograms()` and `vu0nPrograms()` for a build without `VU1GEN_ELF` |
| `tools/vu1gen/difftest/vu0.*` | `vu1difftest --vu0`: the interpreter built for VU0 against the translated VU0 programs on synthetic launches |
| `tools/vu1gen/tests/` | `vu1n_tests`: decoder, float notation, image list, ELF reader, hash, runtime |
| `tools/vu1gen/selftest/check_all.sh` | runs every check below in one go (development only) |
| `tools/vu1gen/selftest/vudis_listing.py` | reference side of the decoder self-test (development only) |
| `tools/vu1gen/selftest/compare_compile_commands.py` | checks that the oracle is compiled with the flags of the game's build (development only) |
| `tools/vu1gen/cmake/targets.cmake` | the targets; `CMakeLists.txt` makes the folder a project of its own |
| `tools/vu1gen/cmake/ps2recomp.cmake` | hook that adds the targets to a PS2Recomp build without a patch |
| `tools/vu1gen/devbuild.cmd` | configures and builds the development tree |

## Development build

The build tree is `D:/Projects/Recomps/mksm-vu1-build`, configured from the PS2Recomp tree
`D:/Projects/Recomps/ps2recomp-pgs` (pinned commit plus patches 0001-0032) with the arguments of the quick profile
of `scripts/build.ps1` (RelWithDebInfo, `scripts/quick-profile.cmake`: `/O2 /Ob2` for everything but the runner,
`PS2X_ENABLE_AGRESSIVE_LOGS=OFF`, no LTO) plus `-DCMAKE_PROJECT_PS2Runtime_INCLUDE=tools/vu1gen/cmake/ps2recomp.cmake`.
That file defers an `include(targets.cmake)` to the end of `ps2xRuntime/CMakeLists.txt` (a deferred call cannot
`add_subdirectory`), so the targets live in the scope of `ps2xRuntime` and their outputs go to `<build>/vu1gen/`.

From Git Bash (the script loads the Visual Studio environment itself; `cmake`, `ninja` and `cl` are not on the PATH):

```
cd /d/Projects/Recomps/mksm-vu1
export MKSM_VU1_PS2RECOMP=D:/Projects/Recomps/ps2recomp-pgs
export MKSM_VU1_BUILD=D:/Projects/Recomps/mksm-vu1-build
export MKSM_VU1_DEPS=D:/Projects/Recomps/mksm-ps2-recomp/PS2Recomp/out/build-quick/_deps
export MKSM_VU1_PARALLEL_GS=D:/Projects/Recomps/parallel-gs
./tools/vu1gen/devbuild.cmd                 # configures when needed; builds vu1gen, vu1n_tests, vu1difftest
./tools/vu1gen/devbuild.cmd vu1difftest     # one target
./tools/vu1gen/devbuild.cmd -configure      # runs the configure step again
```

`MKSM_VU1_DEPS` and `MKSM_VU1_PARALLEL_GS` make CMake use dependency sources that are already on disk
(`FETCHCONTENT_SOURCE_DIR_*`, read in place); FFmpeg's prebuilt package (35 MB) is downloaded into the build tree on
the first build of `ps2_runtime`, and its DLLs are staged next to `vu1difftest.exe`. Measured: configure 11 s,
`ps2_runtime` with its dependencies (169 steps) 43 s with 8 jobs, the targets of this folder a few seconds.

The oracle is compiled as in the game's quick build: the compile commands of `vu/ps2_vu1_core.cpp`,
`ps2_vu1_upper.cpp`, `ps2_vu1_lower.cpp`, `ps2_memory.cpp`, `ps2_vif1_interpreter.cpp` and `gs/ps2_gif_arbiter.cpp`
in `mksm-vu1-build/compile_commands.json` have the same flags and definitions, token for token, as in
`mksm-ps2-recomp/PS2Recomp/out/build-quick/compile_commands.json` (`/EHsc /Zi /DNDEBUG -std:c++20 -MD /O2 /Ob2`,
no `/fp` option, so `/fp:precise`, and no `/arch`); only the paths differ. To repeat the check (exit code 0 and
`ALL SAME`):

```
python -I tools/vu1gen/selftest/compare_compile_commands.py D:/Projects/Recomps/mksm-vu1-build \
    D:/Projects/Recomps/mksm-ps2-recomp/PS2Recomp/out/build-quick
```

Those six sources and their headers are byte for byte the same in `ps2recomp-pgs` and in the game's patched
`mksm-ps2-recomp/PS2Recomp` (compared with `cmp` on 2026-11-11). And the build behaves like the game's on real data:
see the harness sanity below.

A build from nothing (the tree deleted) with the commands above took 73 s: configure 19 s, build 52 s.

The folder also configures on its own (no PS2Recomp, no oracle): `cmake -S tools/vu1gen -B <dir> -G Ninja` inside a
Visual Studio environment gives `vu1gen` and `vu1n_tests`.

## Everything at once

After a build, one script runs every check described below and says PASS or FAIL for each (1 min 45 s to 2 min 15 s;
`--quick` takes the first 1000 launches of each capture file, 20 s):

```
export MKSM_VU1_BUILD=D:/Projects/Recomps/mksm-vu1-build
export MKSM_VU1_ELF=D:/Projects/Recomps/mksm-ps2-recomp/game/SLES_535.24
export MKSM_VU1_CAPTURES=D:/Projects/Recomps/mksm-ps2-recomp/logs/vu1cap
export MKSM_VU1_GAME_BUILD=D:/Projects/Recomps/mksm-ps2-recomp/PS2Recomp/out/build-quick
export MKSM_VU1_STUDY=D:/Projects/Recomps/vu1-study
bash tools/vu1gen/selftest/check_all.sh [--quick]
```

Its output on 2026-11-11 (exit code 0; the reports are in `mksm-vu1-build/check/`):

```
PASS  unit-tests         vu1n_tests: 30 cases, 1069 checks, 0 failed checks in 0 cases
PASS  images             image cut    ELF 0x4A2370  hash 8A34F4A8F0CE0620  pairs 2048 (own 1932)  reserved 1 (own 0)  MSCAL entries 14  subroutines 1
PASS  listing            the listings of vu1gen and vudis.py are identical (32780 lines)
PASS  oracle-flags       ALL SAME
PASS  decoder            decode check: 97518848 pairs, 0 different: PASSED
PASS  kick               kick check: 20000 random packets: 17676 sent by both with the same bytes (4448 wrap at 16 KB, 455 of exactly 64 KB, the largest 65536 bytes), 2324 ref
PASS  captures           sanity 11964 of 11997 consecutive records; MSCNT by execute() = by resume() in 5830 of 5830 and 12112 of 12112 launches
PASS  self                  all            30000    1232.2    24.37     260.0      30000    30000          0           0        0
PASS  self-fault            comparison machinery: PASSED
PASS  coverage              all            30000    1232.2    24.37     260.0          0        0          0       30000        0 |   1036.2
0 failed, 0 skipped; outputs in D:/Projects/Recomps/mksm-vu1-build/check
```

Run it again after any change to the decoder, the runtime or the difftest. Once translated programs are linked, the
`captures` line is where their mismatches show (its exit code is then the comparison's).

## Tools

In the commands below `B=D:/Projects/Recomps/mksm-vu1-build`, `ELF=D:/Projects/Recomps/mksm-ps2-recomp/game/SLES_535.24`,
`CAP=D:/Projects/Recomps/mksm-ps2-recomp/logs/vu1cap`, run from the worktree.

### vu1gen

```
$B/vu1gen/vu1gen.exe --elf $ELF --images config/vu1_images.txt [--listing $B/selftest/cpp]
```

Reads the four images from the ELF (through its program headers), refuses an image whose hash is not the one in the
configuration, decodes every pair and prints one line per image. `--listing` writes `listing_<image>.txt` (the
study's raw listing format) and `usage_<image>.txt` (every decoder field, three lines a pair). Measured output:

```
image small  ELF 0x49BAE0  hash F6DCE9B3599C989A  pairs 2048 (own 17)  reserved 0 (own 0)  MSCAL entries 1  subroutines 0
image front  ELF 0x49BB70  hash 61FEBE6F1C6A31CC  pairs 2048 (own 1392)  reserved 0 (own 0)  MSCAL entries 9  subroutines 0
image game   ELF 0x49E6F0  hash 65ACC9AE7D1E0A07  pairs 2048 (own 1936)  reserved 0 (own 0)  MSCAL entries 12  subroutines 0
image cut    ELF 0x4A2370  hash 8A34F4A8F0CE0620  pairs 2048 (own 1932)  reserved 1 (own 0)  MSCAL entries 14  subroutines 1
```

The hash is the one the capture files are named by: 64-bit FNV-1a with the offset basis 1469598103934665603, which is
the standard basis without its last decimal digit (`imageHash` in `images.cpp`). The three `code_<hash>.bin` of
`logs/vu1cap` equal the ELF images byte for byte.

### Decoder self-test against vudis.py (repeatable)

The generator's decoder must list every pair of the four images exactly as `vudis.py` does, the usage tables
included:

```
$B/vu1gen/vu1gen.exe --elf $ELF --images config/vu1_images.txt --listing $B/selftest/cpp
python -I tools/vu1gen/selftest/vudis_listing.py D:/Projects/Recomps/vu1-study $ELF $B/selftest/py
diff -r $B/selftest/py $B/selftest/cpp && echo IDENTICAL
```

Result: the eight files are identical (4 x 2051 lines of listing, 4 x 6144 lines of usage: 8192 pairs, 16384
instructions, every field). `listing_front.txt` and `listing_game.txt` also equal the study's
`raw_listing_front.txt` and `raw_listing_game.txt` byte for byte; `raw_listing_cut.txt` differs only in its header
and in the place of the end marker (it was written when `vudis.py` still said 1937 own pairs; all 2048 pair lines
are equal). Only two immediates occur in the images (`8388863.0`, `1.0`), so the port of Python's float notation is
covered by the unit tests rather than by this comparison.

### Decoder check against the interpreter itself

```
$B/vu1gen/vu1difftest.exe --decode-check [random pairs, 20000000 by default] [--captures $CAP]
```

Compares `vu1gen::decodePair` with `VU1Interpreter::decodeInstructionPair` (private; reached through an explicit
template instantiation, no change to upstream): every usage field of both instructions, the I E M D T bits, the
shadow register and the suppressed lower write. Result (7 s):

```
   upper words, bits 24..0 exhaustive                 33554432 pairs, 0 different so far
   lower-1 group, bits 24..0 exhaustive               33554432 pairs, 0 different so far
   other lower opcodes, bits 24..11 exhaustive        10403840 pairs, 0 different so far
   random pairs                                       20000000 pairs, 0 different so far
   code_61FEBE6F1C6A31CC.bin                              2048 pairs, 0 different so far
   code_65ACC9AE7D1E0A07.bin                              2048 pairs, 0 different so far
   code_8A34F4A8F0CE0620.bin                              2048 pairs, 0 different so far
decode check: 97518848 pairs, 0 different: PASSED
```

(Checked that it can fail: with RSQRT's latency changed to 12 and the suppressed write dropped in the generator's
decoder it reported 16792 differences, and `vu1n_tests` two failed checks.)

### vu1n_tests

```
$B/vu1gen/vu1n_tests.exe [substring of a case name]
```

Needs no game file. Result: `vu1n_tests: 30 cases, 1069 checks, 0 failed checks in 0 cases`.

### vu1difftest on the captures

```
$B/vu1gen/vu1difftest.exe --captures $CAP --images config/vu1_images.txt
        [--only game] [--limit n] [--self | --self-fault n] [--bench] [--repeat n] [--coverage] [--max-report n]
```

For every record of every `launches_<hash>.bin` (30,000 launches: 5,314 front, 12,520 game, 12,166 cut; the header of
`vu1difftest.cpp` and `captures.h` describe the options and the format) it runs:

1. the oracle: `execute()` at the entry pc on the record's state and data memory, also for an MSCNT (entry pc =
   `state.pc`): the way the glue will enter the interpreter;
2. the launch as upstream's runtime runs it: MSCAL by `execute()`, MSCNT by `resume()`, on a second interpreter that
   keeps its private state from record to record while the records are consecutive;
3. the translation, when the build has a program for the image and the entry: `prepareLaunch` (what `execute()` does
   to the state), then `vu1nRun`, then `compareLaunch` against 1.

Results (16 to 21 s without `--bench`; exit code 0):

| | front | game | cut | all |
|---|---|---|---|---|
| launches (MSCAL + MSCNT) | 5,314 + 0 | 4,439 + 8,081 | 2,305 + 9,861 | 30,000 |
| launches that start with `ebit`, `haltAfterDelaySlot` or `branchPending` set | 0 | 0 | 0 | 0 |
| oracle launches that ran out of cycles or stopped on an error | 0 | 0 | 0 | 0 |
| **harness sanity**: consecutive records compared | 3,999 | 3,999 | 3,999 | 11,997 |
| ... oracle's state after the launch = next record's input, compared fields | 3,999 | 3,994 | 3,971 | 11,964 |
| ... also `mac`, `status`, `top`, `itop`, the enables, `vf00`, `vi00` and the cycle count | 3,999 | 3,994 | 3,971 | 11,964 |
| ... the same for upstream's way (MSCNT by `resume()`) | 3,999 | 3,994 | 3,971 | 11,964 |
| ... pairs that differ / of them with another launch between the two records | 0 / 0 | 5 / 5 | 28 / 28 | 33 / 33 |
| **MSCNT: `execute(startPC = state.pc)` against `resume()`**, true continuation: launches / equal | - | 2,555 / 2,555 | 3,275 / 3,275 | 5,830 / 5,830 |
| ... `resume()` after loading the state (zero-cycle `execute`, branch state put back): launches / equal | - | 5,526 / 5,526 | 6,586 / 6,586 | 12,112 / 12,112 |

- The 11,964 of 11,997 are the numbers of the study's Python model. The 33 pairs that differ do so first in `vf01`
  (29) or `vf04` (4), and in all 33 the captured clock (`state.cycles`) advanced by more cycles than the launch took:
  another program's launch ran between the two records (the index of a record counts its own program's launches).
- "Equal" for the MSCNT rows is: the compared fields of the state, the 16 KB of data memory, the packets, and also
  `mac`, `status` and the number of cycles. So entering the interpreter with `execute(startPC = state.pc)` for an
  MSCNT gives what `resume()` gives on all 17,942 captured MSCNT launches, 5,830 of them against a `resume()` that
  continued the very interpreter that ran the launch before.
- `--self` (the translation is a second interpreter behind `Vu1nProgram` / `vu1nRun`): 30,000 launches translated,
  30,000 compared, 0 mismatches.
- `--self-fault 7` (one result in seven damaged, the kind of damage rotating over every field of the state, a byte
  of data memory, a byte of a packet, the packet count, a packet's size: 172 kinds): 4,285 faults, 3,989 in compared
  fields, all 3,989 reported with the damaged field, the 296 in fields that are not compared not reported, no
  difference without a fault: `comparison machinery: PASSED`.

What the comparison covers (`launch.h`): `vf01..vf31`, `vi01..vi15`, `acc`, `q`, `p`, `i`, `r`, `pc`, `clip`, `ebit`,
`haltAfterDelaySlot`, `stoppedByD/T`, `branchPending`, `branchTarget`, `branchDelay`, bit for bit; the whole data
memory; the packets (count, sizes, bytes). Not `mac`, `status`, `cycles`, `vf00`, `vi00`, `top`, `itop`, the enables.
A launch whose oracle did not end (cycle budget, error) is counted and not compared.

### vu1difftest --bench: the oracle's host time

`--bench` times `execute()` alone with the time stamp counter (best of `--repeat` runs of each launch, 3 by
default); the oracle's packets go to a memory callback, so no GS work is in the numbers. The machine is shared with
another session, and the numbers follow its load: the table is the first of two consecutive runs that agreed within
1 % (all images: 255.3 and 255.8 us a launch); two later runs with other processes at work gave 290.9 and 280.4 us,
and one run during a build was up to 4 times slower on the short launches. Compare the oracle and a translation
within one run.

| image, entry | launches | pairs a launch | cycles a launch | kicks a launch | qwords a launch | us a launch | ns a cycle |
|---|---|---|---|---|---|---|---|
| front `MSCAL 0000` | 5,314 | 1,611.6 | 1,612.6 | 131.16 | 655.8 | 489.0 | 303.3 |
| game `MSCAL 0000` / `06F0` / `0E50` | 1,362 / 1,852 / 1,225 | 21 / 23 / 20 | 23 / 25 / 22 | 0 | 0 | 5.04 / 5.32 / 4.80 | 219 / 213 / 218 |
| game `MSCNT 00A8` | 1,350 | 1,214.4 | 1,427.3 | 3 | 302.9 | 277.0 | 194.1 |
| game `MSCNT 06D8` | 2,432 | 1,426.1 | 1,673.9 | 3 | 355.3 | 322.8 | 192.9 |
| game `MSCNT 07A8` | 1,867 | 1,381.9 | 1,584.7 | 3 | 283.3 | 325.8 | 205.6 |
| game `MSCNT 0E38` | 1,176 | 1,496.8 | 1,715.0 | 3 | 306.4 | 352.8 | 205.7 |
| game `MSCNT 0EF0` | 1,219 | 1,041.5 | 1,186.1 | 3 | 185.3 | 239.5 | 201.9 |
| game `MSCNT 14C0` | 37 | 1,242.1 | 1,409.5 | 3 | 219.6 | 283.3 | 201.0 |
| game, all | 12,520 | 867.3 | 1,004.5 | 1.94 | 191.4 | 200.3 | 199.4 |
| cut `MSCAL 04A0` / `0790` / `0B40` / `0EF0` / `36F0` | 39 / 214 / 1,625 / 408 / 19 | 9 / 13 / 13 / 17 / 17 | 10 / 14 / 15 / 19 / 18 | 0 | 0 | 3.11 / 3.81 / 3.77 / 4.41 / 4.30 | 311 / 272 / 251 / 232 / 239 |
| cut `MSCNT 04E8` | 51 | 816.6 | 1,306.8 | 1 | 191.4 | 183.6 | 140.5 |
| cut `MSCNT 0778` | 89 | 826.0 | 1,332.8 | 1 | 159.5 | 179.4 | 134.6 |
| cut `MSCNT 07F8` | 207 | 646.3 | 923.0 | 1 | 122.2 | 152.5 | 165.2 |
| cut `MSCNT 0B28` | 552 | 964.9 | 1,413.7 | 1 | 163.1 | 221.1 | 156.4 |
| cut `MSCNT 0BA8` | 1,623 | 1,061.3 | 1,482.3 | 1 | 186.6 | 226.0 | 152.5 |
| cut `MSCNT 0ED8` | 3,075 | 1,025.7 | 1,425.2 | 1 | 183.5 | 219.5 | 154.0 |
| cut `MSCNT 0F78` | 352 | 1,342.9 | 1,774.2 | 1 | 204.7 | 297.6 | 167.7 |
| cut `MSCNT 1298` | 3,802 | 1,391.2 | 1,829.5 | 1 | 215.0 | 308.0 | 168.3 |
| cut `MSCNT 36D8` | 1 | 1,204.0 | 1,517.0 | 1 | 148.0 | 266.3 | 175.6 |
| cut `MSCNT 3778` | 17 | 1,881.8 | 2,317.1 | 1 | 196.4 | 419.8 | 181.2 |
| cut `MSCNT 3C50` | 92 | 1,920.7 | 2,366.7 | 1 | 199.7 | 425.7 | 179.9 |
| cut, all | 12,166 | 958.5 | 1,300.3 | 0.81 | 157.6 | 209.7 | 161.3 |
| all images | 30,000 | 1,036.2 | 1,232.2 | 24.37 | 260.0 | 255.3 | 207.2 |

The cycles of a launch include its stalls and the flush of the XGKICK transfer (2 cycles a qword), so "ns a cycle"
is not the cost of an executed pair: the pairs a launch executes are in the second column (from `--coverage`,
below), and the oracle costs 246 ns for each of them on average (255.3 us for 1,036.2 pairs). With a translated
program linked, the same table gets the translation's time and the ratio.

### vu1difftest --coverage: the pairs the captures execute

```
$B/vu1gen/vu1difftest.exe --captures $CAP --images config/vu1_images.txt --coverage
```

Runs every launch a second time on the oracle one pair a call (`execute()` then `resume()` with a budget of one
cycle: `Oracle::runStepping`), which tells which pairs it executes, and lets the tool do at each XGKICK what
generated code will do: `Vu1nHost::kick` on data memory as it is at the instruction. Result (29 s, exit code 0):

| | front | game | cut |
|---|---|---|---|
| distinct pairs executed by the captured launches | 50 | 664 | 795 |
| launches whose stepped run equals the run at once (state with `mac` and `status`, cycles, data memory, packets) | 5,314 of 5,314 | 12,520 of 12,520 | 12,166 of 12,166 |
| XGKICKs executed | 696,996 | 24,243 | 9,861 |
| ... whose packet read whole at the instruction is the packet the interpreter transferred | 696,996 | 24,243 | 9,861 |

- 50, 664 and 795 are the study's numbers (of 1,388, 1,930 and 1,924 reachable pairs). The same pass is what the
  synthetic launches of the brief need to report the coverage they reach.
- **The brief's fact 4 holds on every captured launch**: for all 731,100 XGKICKs the packet copied at the instruction
  equals, byte for byte, the packet the interpreter read two cycles a qword while the program went on. No store
  lands in a packet that is still being transferred, and `kick` sizes and copies the game's real packets as the
  interpreter does. (Checked that it can fail: a wrong qword address at one XGKICK site made 50 of 50 launches
  differ.) This is data dependent: it has to be repeated on the synthetic launches.

### vu1difftest --kick-check

```
$B/vu1gen/vu1difftest.exe --kick-check [packets, 20000 by default]
```

A three-pair program (`XGKICK vi01`, the E bit, its delay slot) on random data memory with a chain of GIF tags of
every format; the interpreter's packet against `Vu1nHost::kick` on the same memory. It first checks that the harness
tells the three ends of an oracle launch apart (`OracleEnd`). Result (1 s):

```
oracle ends: a program that ends (2 cycles), one that never does (65536 cycles: the budget) and a reserved instruction (0 cycles, an error) are told apart: PASSED
kick check: 20000 random packets: 17676 sent by both with the same bytes (4448 wrap at 16 KB, 455 of exactly 64 KB, the largest 65536 bytes), 2324 refused by both, 0 different: PASSED
```

## The translation (stage 2)

### Building it

The translation is part of the development build when the configure step gets the ELF:

```
export MKSM_VU1_CMAKE_ARGS="-DVU1GEN_ELF=D:/Projects/Recomps/mksm-ps2-recomp/game/SLES_535.24"
./tools/vu1gen/devbuild.cmd -configure vu1difftest     # once; later builds keep the cache variable
```

`vu1gen --elf ... --images config/vu1_images.txt --out <build>/generated-vu1 --report <build>/generated-vu1/report.txt`
then runs as a build step (whenever `vu1gen`, the configuration or the ELF changes) and writes `vu1n_small.cpp`,
`vu1n_front.cpp`, `vu1n_game.cpp`, `vu1n_cut.cpp` and `vu1n_table.cpp` there (outside the repository: they quote the
microcode). `vu1n_programs` compiles them `/fp:precise /bigobj` with `VU1N_MATH_REFERENCE` (generated code refuses to
compile without it until the fast helpers exist). The analysis takes 0.1 s, compiling the four units about a minute.
Without `VU1GEN_ELF` the empty table of `difftest/no_programs.cpp` is linked as before.

### How it works

- `vu_flow.cpp` explores every launch start: the MSCAL entries of the configuration with empty pipelines, then,
  transitively, the continuation of every E bit with the pipelines flushed. A continuation carries the VI register a
  branch could still read the old value of and the last JALR's return address, so the refusal of a branch reading
  the VI register written by the pair before counts the E-bit delay slot, as stage 1 asked. The state is the timing
  state of `vutiming.py` without the producer tags: pc, pending branch, E state, cycles left for every VF lane and
  VI register, the divider, the EFU queue and its busy time, the MAC and clip entries in flight, "an XGKICK may be
  active", the link. A pair's stall is calculatePairReadyCycle's; at an XGKICK that may find a transfer active every
  extra wait up to the longest pending latency is tried.
- What the clock decides is a count, taken when the pair executes: divisions in flight for a Q read (0 or 1), EFU
  results in flight for MFP, MAC writers in flight for FMAND / FMEQ / FMOR, clip writers in flight for FCAND / FCEQ /
  FCOR / FCGET. The emitted code keeps rings (`Vu1nRegs::q`, `p`, `mac`, `clip`: element k is the value k producers
  ago, pushed by each producer) and each read site reads a constant element. A count that differs between two states
  at one pair refuses the pair.
- Refused pairs (DESIGN.md fact 5, all checked during the exploration): reserved instruction, outside the image's own
  code, D or T bit, OPMULA / OPMSUB with a mask other than xyz, an upper writing VF00 lanes its lower reads, status
  flag instructions, E bit on a branch or in a delay slot, a branch in a delay slot or in the pair after an E bit, a
  branch reading a VI register the pair before wrote (delaysNextBranchRead), JR without a known return address, a
  full EFU queue or flag pipeline. An entry is handled when no launch start at its pc reaches a refused pair. Upper
  and lower writing the same VF register is supported (the lower's write is dropped, as in the interpreter).
- Emission (`vu_emit.cpp`): per image one function with a switch on the entry pc (NotHandled before anything is
  read), a label per pair reached in sequence, branch pairs followed by a copy of their delay slot and a goto (a
  switch over the known targets for JR / JALR, `UnknownTarget` otherwise), E-bit pairs followed by a copy of the last
  pair and the end of the launch. Each pair: the upper computed into a temporary from the state before the pair, the
  lower executed (its VF write dropped for VF00 and when the upper writes the same register), then the upper's
  result, its MAC flags and its clip value committed. Backward jumps count down `kVu1nLoopBudget`.
- Reference arithmetic (`vu1n.h`): the interpreter's code lane by lane (normalised operands, float32 under round
  toward zero, product-sums as two roundings, the binary64 fix-up of `normalizeFmacExactResult`, DIV / SQRT / RSQRT /
  EFU and FTOI as coded). `std::signbit` is replaced by a bit test: MSVC calls the CRT for it.

### Results (2026-11-11)

`report.txt` (the analysis) against the study's timing table (`tpl_20_common.md` 5.4): equal in every count.

| | front | game | cut |
|---|---|---|---|
| launch starts / states explored | 27 / 2,703 | 36 / 3,671 | 49 / 5,537 |
| reachable pairs (all emitted) | 1,388 | 1,930 | 1,924 |
| pairs with a fixed stall | 37 | 89 | 105 |
| Q reads: last division / the one before / both | 51 / 55 / 0 | 46 / 15 / 0 | 72 / 30 / 0 |
| MFP: last EFU result / the one before | - | - | 9 / 5 |
| FMAND: 0 / 1 writers in flight | - | - | 1 / 2 |
| FCAND: 0 writers in flight | - | - | 29 |
| entries (MSCAL + continuations) / handled | 26 / 26 | 36 / 36 | 42 / 42 |

(`small`: its continuation runs past the 17 own pairs into the shifted front code, so 1 of its 2 entries is refused.)

`vu1difftest --captures ...` with the translation linked: **30,000 launches translated, 30,000 compared, 0
mismatches** (front 5,314, game 12,520, cut 12,166; every MSCAL and MSCNT entry the captures use; no NotHandled, no
UnknownTarget). `check_all.sh` passes as before, its `coverage` line now with the translation compared too.

Checked that it can fail: replacing every "the division before" Q read of the cut program by "the last division"
(31 sites) gave 9,623 mismatches in 12,166 cut launches (first differences in data memory and vf14).

`--bench` (reference arithmetic; the machine is shared, so compare ratios within one run only):

| | oracle us a launch | translation us a launch | speed-up |
|---|---|---|---|
| front | 478.7 | 13.1 | 36.5 |
| game | 200.2 | 77.1 | 2.6 |
| cut | 217.0 | 93.3 | 2.3 |
| all | 256.3 | 72.3 | 3.5 |

The game and cut launches cost about 75 ns a pair: the reference helpers inline to about 330 instructions a pair
(641,849 lines of disassembly for `vu1n_cut.cpp`, a 40 KB stack frame), so a vertex loop does not fit the
instruction cache. That is what stage 3 replaces.

## Fast arithmetic and entry functions (stage 3)

### What changed

- **One function per handled entry** (`vu1n_<image>_<pc>`, `vu1n_run_<image>` dispatches): each holds the pairs the
  launches from that entry reach (the routines only meet at the end of a launch). With one function per image MSVC
  took up to 583 s for `vu1n_game.cpp` and left the game program at 2.7 times the interpreter; now each unit takes
  about 85 s and the code is about twice as large (pairs shared by several entries are emitted in each).
- **No flush to zero.** DESIGN.md 4.1 planned MXCSR 0xFFC0 (flush to zero, denormals are zero) for the fast build.
  It is 0x7F80 in both builds instead, the interpreter's own environment: with the operands normalised explicitly
  (integer operations), every SSE operation then rounds as the interpreter's float code, and only the binary64
  fix-up is left to handle. Flush to zero would change a product-sum with a denormal product by one unit (1.0 -
  2^-140 truncates to 0x3F7FFFFF; the test has it). A denormal result costs a microcode assist; forcing FTZ/DAZ made
  no measurable difference on the captures.
- **The fast helpers** (`vu1n.h`, "the public names of the upper helpers", with the argument written there): ADD,
  SUB, MUL equal the fix-up once a result below FLT_MIN becomes the zero of its sign; MADD, MSUB, OPMSUB take the
  reference for the lanes with a nonzero product below 2^-79 or a product or result at or above 2^127, and are exact
  elsewhere; MAX / MINI are MAXPS / MINPS on normalised operands; ABS, ITOF (multiplication by the exact reciprocal),
  FTOI (CVTTPS2DQ with the positive saturation fixed). Dest is a template parameter; `vu1nCommit<Dest>` blends. The
  lower instructions, DIV and the EFU are the same scalar code in both builds.
- **MAC flags only where they are read**: the exploration keeps, with MAC readers in the image, the pcs of the last
  flag writers (`TState::macHist`), so a read with k writers in flight names its producer (`PairFlow::macNeeded`).
  Only those producers compute flags (with the reference helper); the others push a dummy so the ring stays aligned.
  The cut program has 3 such producers. (The tracking adds states: game 3,671 to 4,565, cut 5,537 to 7,594.)
- Targets: `vu1n_programs` is the fast build, `vu1n_programs_ref` the reference one, linked into `vu1difftest_ref`
  (`devbuild.cmd vu1difftest vu1difftest_ref`).

### Results (2026-11-11)

- `vu1difftest` (fast) and `vu1difftest_ref`: **30,000 launches translated and compared, 0 mismatches** each.
- `vu1n_tests` (`tests/math_tests.cpp`): every fast helper against the reference, bit for bit, on operands built to
  part them (exponent 0 and 255, tiny and huge exponents, products near 2^-79, 2^-126 and 2^127, product-sums that
  cancel to within three units, integers as floats, FTOI near its limits; dest masks xyzw, xz, w; vector and
  broadcast forms): 0 mismatches with `VU1N_MATH_FUZZ=20000000` (14 FMAC runs, OPMULA / OPMSUB, MAX, MINI, ABS, ITOF
  and FTOI in all four forms; 60 s). Checked that it can fail: with the exact-lane detection switched off it reported
  227,206 FMAC and 46,774 OPMSUB mismatches at the default 200,000 vectors.
- `--bench` (one run, the machine shared):

| | oracle us a launch | fast us a launch | speed-up | reference build us a launch |
|---|---|---|---|---|
| front | 485.9 | 2.86 | 170 | |
| game | 191.5 | 3.18 | 60 | |
| cut | 200.8 | 2.80 | 72 | |
| all | 247.4 | 2.97 | 83 | 8.37 (30 times) |

  About 2.4 ns a cycle of the interpreter's clock, 2.9 ns an executed pair.

## Synthetic launches

```
$B/vu1gen/vu1difftest.exe --captures $CAP --images config/vu1_images.txt --coverage --synthetic 20000 \
        [--seed n] [--synthetic-out $B/synthetic]
```

After the captures of each image, `--synthetic n` runs n launches built from up to 1,024 of its records (`synthetic.cpp`):
one in 64, 16, 6 or 3 float-like words (exponent 1..254) of VF01..VF31, ACC, Q, P, I and of the 16 KB of data memory
changed (sign, exponent by up to 3, a large mantissa change, a few units in the last place, or one of a list of
special values: zeros, exponent 255, FLT_MAX, FLT_MIN, a denormal, 1.0, 2^-70, the colour constant). VI registers and
words with exponent 0 (counts, pointers, flags, the low words of GIF tags) are kept, so the loops keep their counts.
Three launches in four start at the base's entry, the fourth at every handled entry in turn (entries the captures
never launched included). Each launch: the oracle at once, the oracle one pair a call (coverage, and its packets
read at each XGKICK), the translation; compared as a captured launch. A mismatching launch is written to
`--synthetic-out` as `launches_<hash>.bin` with `code_<hash>.bin`, which `--captures <that folder>` replays.

Fact 4 (the packet read whole at the XGKICK is the packet the interpreter transfers) is a property of the data, and
changed data breaks it: a float-like GIF tag word changed makes a packet run into memory the program writes next.
Such launches are counted ("transfer") and their packets compared with the read at the instruction (what the
translation promises); state and data memory are still compared with the oracle. The first run, before that rule,
reported 64 mismatches, all of this kind and only in the packets; replayed with `--coverage` every one of them showed
"read at the instruction" differing from "transferred".

Result (2026-11-11, seed 1, 20,000 a image, 1 min 56 s with the captures and `--coverage`):

| | front | game | cut |
|---|---|---|---|
| launches / oracle ended / out of cycles / oracle error | 20,000 / 16,930 / 2,981 / 89 | 20,000 / 19,097 / 48 / 855 | 20,000 / 18,748 / 395 / 857 |
| translated and compared / mismatches | 16,930 / 0 | 19,097 / 0 | 18,748 / 0 |
| of them "transfer" (fact 4 broken by the changed data) | 182 | 118 | 0 |
| reachable pairs executed (captures alone) | 927 of 1,388 (50) | 1,873 of 1,930 (664) | 1,616 of 1,924 (795) |

The launches that run out of cycles start mostly at continuations with a base state of another routine (their input
headers do not fit). The pairs still not executed are mostly in the front end's routines the captures never launch.

## The runtime interface (`runtime/`)

What is decided, and why, where the brief left room:

- `Vu1nHost::kick(data, qword)` copies the packet at the XGKICK into the host's arena (`kicks` holds offset and size
  of each, in order). The size comes from the same tag walk as the interpreter's transfer (`progressXgkick`): NLOOP,
  EOP, FLG and NREG of each tag, PACKED / REGLIST / IMAGE (FLG 3 like IMAGE), tags up to the first EOP, addresses
  wrapping at 16 KB.
- Where the interpreter reports an error and sends nothing (a packet that would pass 64 KB, which includes memory
  without any EOP tag), `kick` records nothing, returns false and counts the XGKICK in `Vu1nHost::dropped`. Generated
  code goes on (it need not look at the result): the launch still returns `Done`. The interpreter itself stops the
  launch there, so such a launch is not comparable: `vu1difftest` sees the oracle's error (a new entry in upstream's
  runtime log) and puts the launch aside.
- A launch records at most 1 MB of packets (`kVu1nMaxLaunchPacketBytes`; the interpreter cannot send more than 512 KB
  in its 65536 cycles): a bound for launches that run away. Beyond it `kick` drops too.
- `Vu1nProgram` is a plain struct the generated table fills: `name`, `image` (16 KB), `entryFlags` (one byte per
  pair: `kVu1nEntry`, `kVu1nEntrySnapshot`), `mxcsr`, `run`. `handles()` and `needsSnapshot()` read the flags; an
  address that is not a pair of micro memory is never an entry.
- `Vu1nProgram::mxcsr` is the MXCSR the program's arithmetic was compiled for: `kVu1nMxcsr` of `vu1n.h`, 0x7F80
  (round toward zero) with `VU1N_MATH_REFERENCE`, the same in the default build (the first plan, 0xFFC0 with flush to zero and denormals are zero, was dropped: see
  "Fast arithmetic and entry functions").
  `vu1nRun` sets it around the launch and puts the caller's value back on every way out, an exception included.
- `vu1nRun` returns `NotHandled` without touching anything for an entry the program does not handle; otherwise it
  empties the host's lists first.
- `vu1nPrograms()` is defined by the generated table (`difftest/no_programs.cpp` stands in for a build without
  `VU1GEN_ELF`); `vu1nFindProgram()` compares all 16 KB.
- `vu1n.h` does not include upstream's `runtime/ps2_vu1.h` (`VU1State` is only declared), so the runtime and its
  tests build without PS2Recomp; generated code includes that header itself, before `vu1n.h`.

## In the game (2026-11-11)

`src/vu1_runtime.cpp` (`mksmInstallVu1`, called from the override module) replaces the two VIF1 callbacks of
upstream's runtime, MSCAL and MSCNT, so no upstream patch is needed. `scripts/build.ps1` passes
`-DCMAKE_PROJECT_PS2Runtime_INCLUDE=tools/vu1gen/cmake/ps2recomp.cmake` and `-DVU1GEN_ELF=<the game's ELF>` to the
runtime's configure step; `cmake/targets.cmake` then translates the images during the build into
`<build>/generated-vu1` and links `vu1n_programs` and `vu1n_runtime` into `ps2EntryRunner` (their own libraries,
`/fp:precise`, no `/GL`).

| `MKSM_VU1` | What runs |
|---|---|
| `1` or unset | the translation; an entry it does not handle, or an `UnknownTarget`, goes to the interpreter (never seen in the game) |
| `0` | upstream's interpreter, as before |
| `verify` | the interpreter is authoritative; the translation runs every launch on a copy and is compared (state, data memory, PATH1 packets) |
| `verify:<n>` | the translation is authoritative, at full speed; a second interpreter checks one launch in n on a copy |

`MKSM_VU1_STATS=1` prints the counts every 10 s in the normal mode; `MKSM_VU1_DUMP=<folder>` writes the launches
that differ in the capture format (`--captures <folder>` replays them). The glue prepares a launch as `execute()`
does (`prepare()`), keeps a snapshot for the entries flagged `kVu1nEntrySnapshot`, hands the interpreter an MSCNT
with `execute(state.pc)` when the interpreter's own bookkeeping is stale, and reports a dropped XGKICK once.

Verified in the game (first level, menus by `MKSM_PAD_SCRIPT`): `verify`, 240 s: 346,246 launches, 0 differ, none
left to the interpreter; `verify:20`, 115 s at full speed: 70,677 launches checked, 0 differ; `verify:1`, 124 s:
0 differ. The opening cutscene went from 2-8 frames a second to 30-36 (20 with the characters on screen); the
translated code is now about 11 per cent of the game thread (`docs/MKSM.md`, 2026-11-11 night).

### The review, and what it changed

Four reviewers compared the lower instructions, the pair order and control flow, the timing exploration and the fast
arithmetic with the interpreter's sources (reports in `D:/Projects/Recomps/mksm-vu1-build/review/`). No wrong result
for any operand values or path of the game's programs. Closed from their notes:

- a MAC flag read whose producer is before the launch is refused ("MAC flags read from before the launch"; no program
  has one), and only the producers some read needs compute their flags (`macNeeded`);
- a JR is followed only through the link register of the last BAL / JALR of its own launch, and the register is
  forgotten when anything else writes it ("JR without a known return address"); the generated code did not change;
- the glue reports a dropped XGKICK packet;
- the argument for the fast arithmetic in `runtime/vu1n.h` is the complete one, and the cases that pin its bounds are
  tests (`tests/math_tests.cpp`: the product bound 2^-79 is tight, at 2^-80 one MADD lane gives +0 for -0).

### Documented differences

- A launch that passes the interpreter's 65536-cycle budget runs to its end in the translation (backward jumps count
  a budget of their own and leave through `vu1nLeave`).
- `mac` and `status` of `VU1State` are not kept across translated launches (no program reads them from before its
  launch; the status flag instructions are refused).
- Fact 4, the packet copied whole at its XGKICK: true on every real launch checked (the captures and the game's
  verify runs), false for constructed data. A run-time check is designed and not built: a lower bound on the cycle of
  each store against the transfer's position, and the launch handed back to the interpreter from a snapshot when a
  store can still reach a qword not yet transferred.

## VU0 (2026-12-06): the game's VU0 image translated, exact on 4.6 million synthetic launches, 31 to 100 times the interpreter

The same generator translates the game's VU0 microprograms, which upstream's runtime runs in
`PS2Runtime::executeVU0Microprogram` (14 per cent of the game thread in 3D: about 22,000 launches a second from three
entries, 6.4 us each in the interpreter).

### The image and its configuration

`config/vu0_images.txt` (`unit vu0` as its first line; the grammar is in its header). VU0 micro memory is assembled
from several uploads: `piece <micro address> <ELF address> <bytes>` lines, zero where no piece is, the 64-bit FNV-1a
hash of `imageHash` over the 4 KB. The one image, `scene`: micro 0x0000..0x0680 from ELF 0x49B448, 0x0680..0x0690
from 0x49B480, 0x0690..0x0800 from 0x49B068, 0x0800..0x0A50 from 0x49B1E0, zero after; hash `C6A01BC1D56A3063`,
equal to the code half of a dump of VU0 memory taken at the first upload of the first level (the dump's data half is
all zero: the game writes its inputs later). 330 pairs of code; the 16 VCALLMS targets of the EE code are its
entries (0x0008, 0x04B8, 0x0588 are the ones the first level runs).

```
$B/vu1gen/vu1gen.exe --elf $ELF --vu0-images config/vu0_images.txt [--listing <folder>] [--out <folder>] [--report <file>]
image scene  VU0, 4 pieces  hash C6A01BC1D56A3063  pairs 512 (own 330)  reserved 0 (own 0)  VCALLMS entries 16  subroutines 0
image scene  697 states, 24 entries, 23 handled, 330 pairs emitted
```

`--images` and `--vu0-images` may be given together (the build does); with `--out` both tables are always written
(`vu1n_table.cpp`, `vu0n_table.cpp`, empty for a unit without a configuration), with `vu0n_<image>.cpp` per VU0 image.

### What changed in the generator

- The decoder takes a unit (`VuUnit`): on VU0, `decodeLowerUsage` reserves MFP (special 0x64), XGKICK (0x6C), the
  EFU instructions (0x70..0x7A, 0x7C, 0x7D) and WAITP (0x7B), so they are refused as reserved. `--decode-check` now
  also compares the decoder with the interpreter built for VU0 (the lower-1 group exhaustively and 2 million random
  pairs): 0 different.
- `ProgramFlow` carries the unit's size and pc mask (0xFFF for VU0: branch targets, the next pc and JR targets wrap at
  4 KB, as `microAddressMask()`).
- **Timed reads per entry.** The classes of the timed reads (Q, P, MAC, clip) used to be one per pair over every
  launch, and a pair with two refused every entry that reached it. The VU0 image has one: the MULq at 0x00D8 sees the
  division before the last (class 1) in the launches from 0x0000, 0x0008, 0x0038 and 0x0060, and the last (class 0:
  no division in flight, the launch's input Q) from 0x00D0. Since the code is one function per entry, the classes are
  now kept per launch start and merged per entry (`TimedClasses`, `LaunchFlow::classes`, `EntryInfo::classes`); an
  entry is refused only when its own launches see two answers. The VU1 programs have no such pair: their output is
  unchanged.
- The emitter in VU0 mode: symbols `vu0n_<image>...`, no `Vu1nHost` parameter (no XGKICK), the data memory helpers
  `vu0nLq` / `vu0nSq` / `vu0nIlw` / `vu0nIsw` (`vu1n.h`: the qword address wraps at 256, the interpreter's
  `& (dataSize - 1)` with dataSize 0x1000), JR / JALR targets `& 0xFFF`; `emitVu0Table`.
- **The VU1 output is byte for byte what it was**: the four `vu1n_*.cpp`, `vu1n_table.cpp`, `report.txt` and the
  listings regenerated before and after the change and compared with `diff -r`; the build left the files in
  `generated-vu1` untouched (`writeFileIfChanged`), and the captures give 30,000 / 0 mismatches as before.

The analysis (`report.txt`): 28 launch starts, 697 states, 331 reachable pairs; all 16 VCALLMS entries and 7 of the
8 continuations handled. Refused: the continuation 0x0A50, after the last E bit, which runs into the zero pairs past
the code ("outside the image's own code"). No entry can reach an indirect jump (no snapshot needed); there is no
backward branch in the image, so every launch is a short straight path (13 to 68 VU cycles, far from the
interpreter's 4096-cycle VU0 budget); the programs never store to data memory.

### The runtime interface (`vu1n_api.h`)

```cpp
constexpr uint32_t kVu0nCodeBytes = 0x1000u, kVu0nDataBytes = 0x1000u;
struct Vu0nProgram {
    const char *name; const uint8_t *image; const uint8_t *entryFlags; uint32_t mxcsr;
    Vu1nStatus (*run)(VU1State &state, uint8_t *data, uint32_t entryPc);
    bool handles(uint32_t entryPc) const; bool needsSnapshot(uint32_t entryPc) const; };
const Vu0nProgram *vu0nPrograms(size_t &count);              // the generated vu0n_table.cpp (empty in no_programs.cpp)
const Vu0nProgram *vu0nFindProgram(const uint8_t *microMemory); // compares the 4 KB
Vu1nStatus vu0nRun(const Vu0nProgram &program, VU1State &state, uint8_t *data, uint32_t entryPc); // MXCSR guard
```

How the glue runs a VCALLMS (as `executeVU0Microprogram`): entry = address & ~7 (below 0x1000); the state prepared as
`m_vu0.reset()`, `copyVu0ContextToState()` and `execute()`'s prologue leave it (pc = entry & 0xFFF; `ebit`,
`haltAfterDelaySlot`, `stoppedByD/T`, `branchPending` false; `branchTarget` = `branchDelay` = 0; `top` 0, `itop`
from the context; VF00 = (0, 0, 0, 1)); `vu0nRun`; on `Done` the state goes back with `copyVu0StateToContext()`.
`NotHandled` touches nothing (interpret instead). `UnknownTarget` cannot happen with this image (no JR / JALR).

What a translated VU0 launch does not reproduce, as for VU1: `mac` and `status`. `state.status` is left as it came in
and `state.mac` holds whatever the MAC ring ends with (only the producers an FMAND sees compute flags). The EE never
observes them: the game never reads the status register with `CFC2`, and each of its 73 reads of VI17 (MAC) and 6 of
VI18 (clip) follows, within a few instructions, a VU0 macro instruction that rewrites those flags. Everything else
copied back is exact: VF, VI, ACC, Q, P, I, R, clip, ITOP, PC, `stoppedByD/T`, and the 4 KB of data memory.

### Checking it

`vu1difftest --vu0 <dump>` (`difftest/vu0.cpp`): the interpreter built for VU0 (`VU1Interpreter::Unit::VU0`, the
micro memory in a `PS2Memory` fixture's VU0 code so that its decode cache works as in the game) run exactly as
`executeVU0Microprogram` runs it (`reset()`, the state as `copyVu0ContextToState()` makes it, `execute(code, 0x1000,
data, 0x1000, ..., entry, top 0, itop, 4096)`), against `vu0nRun` on the prepared copy, for `--vu0-launches`
synthetic launches (20,000 by default) from every handled entry. The dump (8 KB: VU0 code, then data, taken in the
game; outside the repository) gives the code, which must be a translated image. A launch's floats are drawn from one
of three profiles: "scene" (55 %: exponents 2^-15..2^15, small integers and halves, 1 in 32 special), "wide" (30 %:
any normal exponent, 1 in 8 special) and "raw" (15 %: any 32 bits, 1 in 4 special); the specials are zeros,
denormals, exponent 255, the extremes of the normal range, 2^-70, 2^64 and small constants. VI registers are 16-bit
values (small ones one time in four), R has its fixed exponent, MAC, clip, status, ITOP and the D/T enables are
random; data memory is the dump's one launch in eight, synthetic words otherwise. Compared: every field of
`VU1State` but `mac`, `status` and `cycles` (the branch and E state, the constants and the inputs included), and the
4 KB of data memory. `--coverage` also steps the first 4,000 launches of each entry one pair a call (the pairs
executed, and that the stepped launch equals the launch at once), with `--vu0-images` against the pairs each entry
can reach; `--bench` times both sides (best of `--repeat` runs, 2,000 launches an entry); `--vu0-fault n` damages one
translated result in n, rotating over every compared field and data memory, and passes when exactly those are
reported with the damaged field.

```
$B/vu1gen/vu1difftest.exe --vu0 D:/Projects/Recomps/mksm-vu1-build/vu0_c6a01bc1.bin --vu0-images config/vu0_images.txt \
        [--vu0-launches n] [--vu0-entry 0x0008] [--seed n] [--coverage] [--bench [--repeat n]] [--vu0-fault n]
```

Results (2026-12-06):

- `vu1difftest`, seed 3, 200,000 launches an entry: **4,600,000 launches compared, 0 mismatches** (23 entries; none
  ran out of cycles or stopped on an error); `vu1difftest_ref` (reference arithmetic), seed 2, 50,000 an entry:
  1,150,000 compared, 0 mismatches.
- Coverage: 328 of the 330 reachable pairs executed; the stepped launches (92,000) all equal the launches at once. The
  two never executed, 0x02A0 and 0x02A8, cannot run: they follow `IBNE vi01, vi02` at 0x0290 with vi01 from FCAND (0
  or 1) and vi02 = 0x555.
- `--vu0-fault 7`: 6,571 results damaged, all 6,571 reported with the damaged field, no other report.
- Checked that it can fail: the class-1 Q read at 0x00D8 of the entry 0x0008 changed to class 0 in the generated
  source: 2,636 of 5,000 launches differ (first in vf10).
- `--bench` (2,000 launches an entry, best of 5; the game was being built on the machine at the time, so the
  interpreter's times are higher than the 6.4 us measured in the game; compare ratios):

| entry | VU cycles | interpreter us | translation us | speed-up |
|---|---|---|---|---|
| 0x0008 | 38 | 10.47 | 0.267 | 39 |
| 0x04B8 | 24 | 8.09 | 0.140 | 58 |
| 0x0588 | 32 | 8.91 | 0.169 | 53 |
| all 23 entries | 31.4 | 8.59 | 0.169 | 51 |

  The interpreter's time includes `reset()` and the state copy, the translation's the state copy and the prologue.

`check_all.sh` runs `vu0-images`, `vu0` (100,000 launches an entry, 5,000 with `--quick`) and `vu0-fault` when
`MKSM_VU0_DUMP` names the dump.

### In the build

`cmake/targets.cmake` passes `config/vu0_images.txt` to vu1gen and compiles `vu0n_table.cpp` and `vu0n_<image>.cpp`
into the same `vu1n_programs` / `vu1n_programs_ref` libraries; `vu0nFindProgram` and `vu0nRun` are in `vu1n_runtime`.
The game's build (`scripts/build.ps1`, which passes the hook and `VU1GEN_ELF`) picks them up without a change: the
runner already links both libraries. Without `VU1GEN_ELF`, `difftest/no_programs.cpp` defines both empty tables.

## Undo log instead of the data snapshot (2026-12-06)

A launch from an entry flagged `kVu1nEntrySnapshot` may end with `UnknownTarget`, part-way through. The glue used
to copy the 16 KB of data memory before each such launch; in the game's cutscene (image `cut`, 14 such MSCNT
continuations, part of about 65,000 launches a second) that copying was a few per cent of the game thread, and no
launch has ever ended so. Now `vu1nSq` and `vu1nIsw` (so the VU0 forms too) record the qword they are about to change
while the global `vu1nUndo` points to a `Vu1nUndoLog`; the caller sets it around such a launch and, after an
`UnknownTarget`, puts the qwords back with `vu1nUndoStores` (last first). The state is still copied whole. Test:
`undo_log_puts_back_what_the_stores_changed` (`vu1n_tests`, which `scripts\build.cmd -Tests` now runs).

## Next

0. Done on 2026-12-04 in upstream's VIF1 (`patches/0033`): a launch runs at the next command that waits for VU1
   or at the end of the transfer; the glue's callbacks are called then, unchanged.
1. The run-time check of fact 4 above.
2. Coverage of the remaining pairs: synthetic bases fitted to each entry (a captured state of the same routine), or
   records captured from the front end's other routines.
3. VU0: translated and checked offline (above, "VU0"); the glue in the override module and a `verify` mode in the
   game are next.
4. Possible later speed: VF registers kept in `__m128` locals instead of `Vu1nRegs` in memory; operand normalisation
   skipped for registers known to hold normalised values (FMAC results); the code duplication of the entry functions.

## Notes from stage 1 for the next stages

Control flow (port `vucfg.py`), timing exploration (`vutiming.py`), emission, the arithmetic helpers, the translation
side of the difftest. Things this stage found or fixed that they should know:

- **The decoder is the interpreter's**, proven on every encoding (above), not only on the game's. `Instr` has the
  usage fields under the interpreter's names and a normalised form for the emitter (`Op`, `Operand`, `toAcc`, `bc`,
  `fixedPoint`, `imm`, `memBase`/`memStep`, `linkReg`, `jumpReg`, `kickReg`).
- **Plugging the translation into `vu1difftest`**: replace `difftest/no_programs.cpp` in the `vu1n_programs` target
  (`cmake/targets.cmake`) by the generated sources (they go to `D:/Projects/Recomps/mksm-vu1-build/generated-vu1/`,
  never into the repository; compile them `/O2 /fp:precise`). Nothing else changes: the tool finds the program with
  `vu1nFindProgram`, asks `handles(entryPc)`, runs `vu1nRun` and compares. An `UnknownTarget` from an entry without
  `kVu1nEntrySnapshot` is reported as an error.
- **How a translated launch must be prepared** (`prepareLaunch` in `difftest/launch.cpp`, and so the glue): as
  `execute()` does, for an MSCNT too: `pc` = entry, `ebit`, `haltAfterDelaySlot`, `stoppedByD/T` false,
  `branchPending` false, `branchTarget` = `branchDelay` = 0, `top`, `itop`, `vf00`. The oracle of the comparison is
  `execute()` at the entry pc, which was shown equal to `resume()` on every captured MSCNT.
- **What `execute()` at the saved pc cannot keep** is the interpreter's remembered VI value for a branch in the
  first pair of the continuation (the E-bit delay slot wrote a VI register with an instruction that delays the next
  branch read, and the continuation starts with a branch that reads it; `resume()` keeps it). No captured MSCNT
  shows a difference, and a one-off scan with `vudis.py` over all 2048 pairs of the four images found no such
  continuation (the continuations that start with a branch start with `B`, which reads no register; the delay slots
  are NOP, IADDIU or the I-bit immediate). The generator's static refusals (brief, fact 5: a branch reading a VI
  register written by the pair before it) must count the E-bit delay slot as the pair before a continuation.
- **`branchTarget` and `branchDelay` are compared.** After a launch the interpreter leaves `branchPending` false,
  `branchDelay` 0 and `branchTarget` = the target of the last branch taken in the launch (0 when none was taken; the
  value is dead, nothing reads it while `branchPending` is false). Generated code has to store it (a constant store
  at each taken branch is enough), or the brief's list of compared fields has to lose it.
- **A launch that runs away**: the interpreter stops after 65536 cycles in the middle of the program without a flush
  (`OracleEnd::Budget`: counted, not compared). The brief asks for a pair limit in the translation; no status was
  added for it. A possibility: return `Done` with `state.pc` at the pair it stopped before, which is not an entry, so
  the next MSCNT goes to the interpreter.
- **Synthetic launches** (brief, section 6) are not started. `vu1difftest` processes one `LaunchRecord` at a time
  (`processFile`); a generator of synthetic records can feed the same code (the sanity and `resume()` passes only
  make sense for captured sequences), and `--coverage` already tells which pairs a launch executes: 50, 664 and 795
  distinct pairs for the captures, so 1,338, 1,266 and 1,129 reachable pairs of the three programs still wait for a
  launch that runs them.
- **Only the quick profile gives the oracle.** A configure-only test of the hook with `-DCMAKE_BUILD_TYPE=Release`
  (and `-DPS2X_ENABLE_LTO=OFF`, as `scripts/build.ps1 -Release` passes) showed the interpreter's sources with
  `/GL /Oi /Gy /Gw /GF /Zc:inline /fp:fast /arch:AVX2 /GS- /Qspectre-`: `/fp:fast` as the studies said, and `/GL`
  still there although the option of patch 0002 is off (not traced further; upstream's `ReleaseMode.cmake` also
  sets `INTERPROCEDURAL_OPTIMIZATION_RELEASE`, which makes CMake add it). `targets.cmake` warns when `vu1difftest` is configured in a Release tree; the
  targets of this folder get no `/fp:fast` there (`vu1n_runtime`: `/O2 /Ob2 /DNDEBUG /fp:precise`). Generated code
  must get the same treatment when it joins the game's build: its own library, `/fp:precise`, no `/GL`.
- **Benchmarks need an idle machine** (see above).
- The hash of an image is not standard FNV-1a (see `imageHash`).
- `vudis.py` in the study folder says 1932 own pairs for the cut image; the study's `raw_listing_cut.txt` still shows
  the earlier 1937.
