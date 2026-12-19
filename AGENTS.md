# RailwaySDK — mandatory instructions for all coding agents

Applies to Codex, Claude Code and any other contributor. The project owner sets scope and approves architecture changes and merges. This is the single shared instruction source; do not create divergent vendor-specific rules.

## Before editing

- Read ARCHITECTURE.md, ROADMAP.md, BUILDLOG.md and relevant source/tests. Inspect git status, branch and recent commits. Determine active build, assigned scope and existing implementations; do not restart completed work or overwrite another agent's uncommitted changes.
- Work on a feature branch or isolated worktree. Assign disjoint file ownership for concurrent writers; if overlap is necessary, coordinate with the lead and serialize changes. Use at most three parallel subagents per lead by default; no recursive delegation unless the owner approves. Use reviewers for read-only work.
- Do not push directly to main, merge, force-push, delete branches, alter permissions or publish releases without explicit owner approval. Do not commit secrets, local machine paths, generated files or unlicensed content.
- If a change affects architecture, public interfaces, dependencies, project format or build scope, explain it and obtain owner approval before changing the agreed direction. Small local implementation decisions are allowed; record important assumptions.

## Temporary Windows builds

- On the project owner's Windows build machine, use `F:\RailwaySDK-Builds\` exclusively for temporary Git worktrees, project copies, build directories and test artifacts. Use a separate subdirectory per task. This documented workspace root is the sole exception to the local-path rule above. Keep it out of source code and shared project settings.
- Verify the destination is writable and has enough free space before starting. Never use `C:\` or the Windows user profile as a fallback. If the destination is unavailable, report the blocker before creating a copy or starting the build.
- After successful validation, preserve required reports and verify all changes and commits are saved outside the temporary workspace. Check untracked and ignored files too. Remove only unused temporary workspaces and artifacts created for this task. Use `git worktree remove` without force for linked worktrees. If ownership, active use or backup status is uncertain, leave the files in place and report them.

## Technical rules

- Native C++ is the primary language and remains available to SDK consumers and custom vehicle/route plugins. Blueprints and data assets are optional authoring/integration tools; do not move physical computation into Blueprint graphs.
- Keep the mathematical simulation core independent of Unreal types where practical; UE adapters handle engine lifecycle, rendering, UI and centimetres. Use SI units internally, explicit coordinate frames, double precision where needed, stable IDs and versioned data contracts. Never silently mix degrees/radians or metres/centimetres.
- Use the SDK's own mathematical track geometry as source of truth, not UE splines or mesh collision. Do not use rendering frames as the physical integration clock. Plan fixed-step simulation, explicit state and repeatable tests; do not promise bitwise determinism without evidence.
- No HSB-specific hardcoding in reusable modules. Respect runtime/editor separation. Do not add optional external dependencies as mandatory runtime requirements.
- Never invent measured vehicle data or claim physical accuracy from placeholder curves. Document provenance, units, validity range and assumptions. Distinguish implemented/tested features from proposals.
- Keep changes small, maintain working behavior, validate inputs, use meaningful logs, and add regression tests. Follow existing code style and UE conventions. Avoid broad refactors outside assigned scope.

## Delivery and handoff

- Verify relevant build/test commands from actual project files and installed tools. Do not claim a UE compile, editor run, asset import or CI success without executing or obtaining genuine evidence. Mark unavailable checks NOT RUN and give reproduction steps.
- Report changed files, test commands/results, known limitations and remaining work. Update BUILDLOG.md with build number, commit/branch or PR, status and evidence; never mark an entire build complete on partial work.
- The lead integrates subagent results, reviews diffs and resolves interface conflicts; QA reviews independently. Prefer Codex/Claude cross-review on important changes. Both agents must read the latest committed handoff before continuing.
- Keep early builds limited to the roadmap. Deferred editors, vehicle graphs, AI and timetable are not part of Build 001.
