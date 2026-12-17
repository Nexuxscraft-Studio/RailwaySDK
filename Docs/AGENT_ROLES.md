# Shared agent responsibilities

The lead is the active Codex or Claude session, not a separate always-on agent. The owner approves scope and merges. Use the same specialist responsibilities in both tools. Agents are definitions, not running services.

| Role | Scope |
|---|---|
| railway-core | C++ foundation, SI units, simulation clock, math and core tests. |
| railway-definitions | Data definitions, asset discovery, stable identifiers and validation. |
| railway-track | Mathematical track geometry, network topology, rules and turnouts. |
| railway-physics | Railway dynamics, numerical integration and coupled physical models. |
| railway-editor | Unreal editor modes, Slate tools, route wizard and authoring UX. |
| railway-geo | Georeferencing, CRS, elevation datums and terrain data. |
| railway-vehicle | Vehicle composition, physics nodes, controls and cab integration. |
| railway-rendering | Procedural rail/turnout rendering, meshes, instancing and LOD. |
| railway-audio | Physical-state-driven railway audio and MetaSounds. |
| railway-qa | Independent read-only review of correctness, test gaps and integration. |
| railway-docs | Architecture, roadmap, build log and contributor handoff. |

Begin Build 001 with lead + core + QA + docs as needed, at most three subagents simultaneously. For concurrent Codex and Claude sessions, coordinate via feature branches, separate worktrees and BUILDLOG.md; avoid parallel edits to the same files or interfaces. The lead reviews and integrates. QA is read-only. Do not spawn nested agents by default.

## Invocation examples

Codex: "Read AGENTS.md and ROADMAP.md. Delegate the independent core and QA work to railway-core and railway-qa. Wait for results and report actual checks."

Claude Code: "Use railway-core and railway-qa subagents for the assigned Build 001 scope; follow AGENTS.md, wait for their results, and report findings."

Client versions and trust settings affect agent discovery. Verify locally; do not assume the definitions have been loaded. Models inherit the selected parent configuration where supported; no account or credential settings are committed.
