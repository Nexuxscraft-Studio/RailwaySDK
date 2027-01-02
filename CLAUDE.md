@AGENTS.md

## Claude Code

Use the project agents in .claude/agents/ when delegation is helpful. Read Docs/AGENT_ROLES.md for shared responsibilities. Treat the shared AGENTS.md as authoritative; do not duplicate or replace its rules. Use separate worktrees for concurrent writers and wait for their results before integration. Keep normal user permissions and approval prompts intact.

Development platform and GPU rules: follow AGENTS.md and Docs/DEVELOPMENT_SETUP.md. Linux is primary; Windows remains supported. At most one rendering Unreal instance (Vulkan or D3D12) on the whole computer. Windows automated tests use `Scripts/Invoke-GpuTest.ps1`; Linux automated GPU chains are deferred until a native lock/reset-stop wrapper is validated. After a graphics reset stop everything, no repeats; only the owner lifts the block.
