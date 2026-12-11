# Instructions for Claude

The project conventions are in AGENTS.md, shared with the other agents:

@AGENTS.md

## Agents

Whenever the work needs it, set up agents (subagents, workflows) to help with the project. Each one is set up for the
need at the time: its model, its reasoning effort, its tools, and whether it works in a worktree of its own. Give each
a narrow job, tell it what is already known, and have it write its results to a file as it goes.

The rules of AGENTS.md hold for agents too. Only one instance of the game runs at a time and nothing is built while
it runs: agents that only read (reverse engineering, review) can work in parallel, while builds and game runs stay
with one agent or with the main session.
