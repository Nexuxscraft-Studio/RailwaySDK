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

## Test execution and system load

These rules apply to every build and every agent, including Codex, Claude Code, their subagents and future agents. They also apply to scripts that start tests.

- **At most one D3D12 instance on the whole computer**, including Codex, Claude Code, the Unreal Editor and Shipping applications, also across project copies. Run all GPU tests strictly one after another.
- Start every GPU test through `Scripts/Invoke-GpuTest.ps1`. It is the shared lock for all agents: it waits while another test holds it or an Unreal program with rendering runs, also one of the owner, and returns only after the program has ended completely. Never end a program that you did not start.
- A chain of tests must check the exit code of every step and stop at 8 (blocked) and 9 (graphics reset). Do not hide it, for example behind a pipe.
- Before and during long or resource-intensive tests, consider CPU, RAM, GPU load, VRAM and temperatures. Free memory alone is not sufficient. If a value cannot be read, say so; do not assume that it is fine.
- Inform the project owner before unusually high system load: what will run, how many processes and roughly how long. The machine is also the owner's desktop.
- After `DXGI_ERROR_DEVICE_RESET`, `DXGI_ERROR_DEVICE_REMOVED` or a timeout of the graphics driver (Windows TDR), stop the **whole** chain of tests at once, on all agents. **No automatic repeats.** The script then blocks further GPU tests; only the project owner allows them again (`Scripts/Invoke-GpuTest.ps1 -Unblock`). Save the available diagnostics: Unreal logs, crash reports, and Windows event log and error reporting entries with times and driver version. Report the reset to the owner, and record both the reset and a later repeat.
- Tests with NullRHI and C++ compilation may run in parallel, limited to the available resources. Keep separate project copies for tests that write assets.
- Do not repeat checks that have passed without a reason, such as changed code.
- Never state an unproven cause of a crash as fact.

Reason: the driver timeouts during [Build 006.7](Docs/RailwayEditor/BUILD006_07_VALIDATION.md#graphics-driver-reset) and [Build 006.10](Docs/RailwayEditor/BUILD006_10_VALIDATION.md#graphics-driver-reset-and-crash), the second one followed by a crash of the computer.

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
