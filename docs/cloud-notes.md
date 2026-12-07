# Cloud notes (2026-12-07, branch cloud/2026-12-07-discord-rpc)

Done: task 6 (Discord Rich Presence, first step). `patches/0067-discord-rpc-client.patch` (header-only client
`runtime/ps2_discord_rpc.h` + tests `PS2DiscordRpc`) and `src/z_discord_presence.cpp` (starts it when
`MKSM_DISCORD_APP_ID` is set). Off by default.

Verified by tests (Linux, `scripts/linux-tests.sh`): framing, JSON, a full conversation with a fake Discord over a
unix socket, silence without Discord, prompt stop. Inferred only: the Windows named-pipe transport (never compiled
here), Discord's acceptance of the JSON.

Numbering: starts from `vu1-native` (patches up to 0062). Unmerged cloud branches use 0063 (iop-thread-audit), 0064
(heap-jumps), 0065 (iop-interp-bench), 0066 (nlg-return2); 0067 touches only new files, `ps2xTest/CMakeLists.txt` and
`ps2xTest/src/main.cpp` (one line each, in the test list), so a merge may need a trivial conflict fix there. Tasks 2-5
are done on their own branches but not ticked on `vu1-native`.

Left: tasks 8; the room/area/fighter/mode presence (needs the room manager, see docs/QOL.md); the settings switch.

Windows: `scripts\build.cmd -Tests` should pass including "PS2DiscordRpc" (on Windows the fake-Discord cases are
compiled out; only framing and JSON run). To try it: create a Discord application, then with Discord open
`set MKSM_DISCORD_APP_ID=<id>` (optionally `set MKSM_DISCORD_LARGE_IMAGE=<asset key>`) and `scripts\run.cmd 60`: the
Discord profile shows "Playing Mortal Kombat: Shaolin Monks" with the elapsed time. Without the variable, or with
Discord closed, nothing changes and the game logs nothing. If the pipe code fails to compile, that is the unchecked part.
