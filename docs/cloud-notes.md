# Cloud notes (2026-12-07, branch cloud/2026-12-07-cleanups-review)

Done: review of task 8 (small cleanups). Result: nothing left that can be done or verified without the game; task 8 is
marked `[!]` in `docs/CLOUD_TASKS.md` with that reason. Documentation only; no patch, no test run needed (no code changed).

State of the queue (all on unmerged branches, start from `vu1-native`, patches 0063-0068 are independent apart from
one-line conflicts in the test lists): task 2 `cloud/2026-12-07-iop-thread-audit` (0063), task 3 `...-heap-jumps` (0064),
task 4 `...-iop-interp-bench` (0065), task 5 `...-nlg-return2` (0066), task 6 `...-discord-rpc` (0067), FTOI test
`...-ftoi-test-volatile` (0068). Tick tasks 2-6 when merging.

Windows: nothing to verify for this branch. Suggested next cloud tasks: write new ones once the branches above are merged.
