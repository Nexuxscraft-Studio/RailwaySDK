# Build log

## Build 001 — RailwayCore validation (2026-12-19)

Branch `feature/build001-railwaycore` from `master` at `4a334d2`. Generated output cleanup in `2ac7f32`, implementation in `632b545`.

- Added the default-enabled RailwaySDK plugin with one runtime module under `Plugins/RailwaySDK`. Its only Unreal dependency is Core. The host, project descriptor and MCP settings are unchanged.
- RailwayUnits uses explicit double quantities. Convert at boundaries and keep SI values inside the simulation. RailwayMath provides stable small-angle sinc and (1−cos x)/x.
- RailwaySimulation returns a step count for the caller to execute. The default is 100 Hz with up to eight steps per call. Excess whole steps are discarded and the fraction survives. Pause ignores incoming time. Reset resumes at zero and keeps settings. Successful reconfiguration resets the timeline.
- Removed 47 previously tracked generated files from the index only and added *.slnx to .gitignore. `git ls-files -ci --exclude-standard` returned no paths.

### Reproduction and evidence

Used an isolated copy of the tracked host with identical plugin sources to keep the existing editor session open. UE 5.9.0 CL 61469031, MSVC 14.44.35230, Windows SDK 10.0.26100.0. Run from the project root in PowerShell with UE executables on PATH.

```powershell
Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE
UnrealEditor-Cmd.exe "$PWD/RailwaySDK.uproject" -unattended -nop4 -NullRHI -nosound -NoSplash '-ExecCmds=Automation RunTests Railway.Core;Quit' '-TestExit=Automation Test Queue Empty' "-ReportExportPath=$PWD/Report" -stdout
```

- Win64 Development Editor succeeded (32 actions). The initial attempt without -NoHotReloadFromIDE stopped because Live Coding was active. UBT warned about the engine Fab plugin's undeclared ToolsetRegistry dependency.
- Temporary standalone MSVC C++20 smoke test exited 0. For every integer FPS from 13 through 360, advancing by 1/FPS for 60 seconds yielded 6,000 steps. Checked sinc(0) = 1.
- Unreal MCP EditorAppToolset.IsPIERunning returned false in the existing editor. Plugin startup was checked separately in the test editor.
- Plugin mounted and emitted `LogRailwayCore: RailwayCore runtime loaded`. FrameTimes emitted `LogRailwaySimulation: Testing fixed-step simulation`.
- Automation exit 0. Report/index.json recorded 5/5 Success with zero errors and warnings per test (Railway.Core.FrameTimes, InvalidInputs, Lifecycle, Precision, Units). QA's 17 FPS boundary case is covered alongside 30, 60 and 144 FPS.
- Startup caveats before the suite ran: 16 generic `LogAutomationTest: Error: Condition failed` messages (cause unverified). The second editor could not bind MCP port 8000, already in use. No persistent configuration changes. For concurrent sessions use a free port via -ModelContextProtocolPort=N.

Status: implementation validated for Win64 Development Editor, awaiting review. No shipping build, physics or gameplay validation.

## Historical bootstrap snapshot

2026-12-17 — repository bootstrap, architecture V1.6, roadmap and shared instructions for Codex and Claude Code; feature branch feature/build001-foundation.

| Check | Status |
|---|---|
| Repository access / initial bootstrap | Done |
| Documentation and agent definitions | Prepared for review |
| Exact UE install / toolchain verification | NOT RUN |
| Blank RailwaySDK.uproject imported | NOT DONE |
| RailwaySDK plugin and RailwayCore implementation | NOT DONE |
| Native/UE compilation and tests | NOT RUN |
| Codex/Claude agent discovery in installed clients | NOT RUN |

No physics or Unreal functionality is implemented. Next: review foundation PR, import the local blank C++ project without overwriting existing Git history, identify engine/SDK/compiler versions, create a minimal reusable plugin and core tests. Record exact commands and outputs when available.

### Entry template

Date; build ID; branch/commit/PR; scope and changed files; test commands and observed results (or NOT RUN + reason); decisions and data assumptions; blockers; next action; status.
