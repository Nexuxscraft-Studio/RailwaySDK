@AGENTS.md

## Claude Code

Use the project agents in .claude/agents/ when delegation is helpful. Read Docs/AGENT_ROLES.md for shared responsibilities. Treat the shared AGENTS.md as authoritative; do not duplicate or replace its rules. Use separate worktrees for concurrent writers and wait for their results before integration. Keep normal user permissions and approval prompts intact.

GPU tests (rules in AGENTS.md, "Test execution and system load"): at most one D3D12 instance on the whole computer, always through `Scripts/Invoke-GpuTest.ps1`. After a graphics reset stop everything, no repeats; only the owner lifts the block.
