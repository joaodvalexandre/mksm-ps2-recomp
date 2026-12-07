# Cloud notes (merged on Windows on 2026-12-08)

All tasks of the 2026-12-07 queue were done in seven cloud runs, each on its own `cloud/2026-12-07-*` branch, and
merged into `vu1-native` after a Windows build with every test and a game run (`docs/MKSM.md`, "2026-12-08").
Patch 0067 was regenerated on Windows on top of 0064 and 0066 (its test registration lines collided with theirs).

| Task | Branch | Result |
|---|---|---|
| 2 IOP thread review | `iop-thread-audit` | `docs/research/2026-12-07-iop-thread-audit.md`; one race fixed (`patches/0063`) |
| 3 heap jumps | `heap-jumps` | `docs/research/2026-12-07-heap-jumps.md`; diagnostic `PS2X_TRACE_GUEST_WRITES=1` (`patches/0064`) |
| 4 IOP interpreter | `iop-interp-bench` | benchmark and a single fetch per step, +6 % on Linux (`patches/0065`) |
| 5 `_NLG_Return2` | `nlg-return2` | `docs/research/2026-12-07-nlg-return2.md`; counters `PS2X_TRACE_EE_TRANSFERS=1` (`patches/0066`) |
| 6 Discord presence | `discord-rpc` | client (`patches/0067`) and `src/z_discord_presence.cpp`, on with `MKSM_DISCORD_APP_ID=<id>` |
| 8 cleanups | `ftoi-test-volatile`, `cleanups-review` | Linux FTOI test fixed (`patches/0068`); nothing else left without the game |

The next queue goes into `docs/CLOUD_TASKS.md` when the owner asks for one.
