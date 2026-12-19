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
./Scripts/Test-RailwayCore.ps1
```

- Win64 Development Editor succeeded (32 actions). The initial attempt without -NoHotReloadFromIDE stopped because Live Coding was active. UBT warned about the engine Fab plugin's undeclared ToolsetRegistry dependency.
- Temporary standalone MSVC C++20 smoke test exited 0. For every integer FPS from 13 through 360, advancing by 1/FPS for 60 seconds yielded 6,000 steps. Checked sinc(0) = 1.
- Unreal MCP EditorAppToolset.IsPIERunning returned false in the existing editor. Plugin startup was checked separately in the test editor.
- Plugin mounted and emitted `LogRailwayCore: RailwayCore runtime loaded`. FrameTimes emitted `LogRailwaySimulation: Testing fixed-step simulation`.
- Automation exit 0. Report/index.json recorded 5/5 Success with zero errors and warnings per test (Railway.Core.FrameTimes, InvalidInputs, Lifecycle, Precision, Units). QA's 17 FPS boundary case is covered alongside 30, 60 and 144 FPS.

### Startup investigation and revalidation (2026-12-19, PR #2)

The first run produced 16 generic condition failures before Railway.Core started. A German-language control with `-DisablePlugins=RailwaySDK` reproduced all 16 without loading RailwayCore. A second German run with the plugin enabled and `-LogCmds="LogAutomationTest VeryVerbose"` identified the failing UE Core smoke tests.

| UE 5.9.0 smoke test | German failed checks | English rerun |
|---|---:|---|
| FUnifiedErrorTest_CreateErrorMessage | 7 | Success |
| FUnifiedErrorTest_CreateErrorMessageWithContext | 4 | Success |
| FStructuredLogFormatTest | 5 | Success |

The engine tests compare localized output with English expectations. For example, the log contained "Leerer Fehler" where the test expects "Empty error". See UE source under `Source/Runtime/Core/Tests` in `Experimental/UnifiedError/UnifiedErrorTests.cpp` and `Logging/StructuredLogFormatTest.cpp`. The validation script selects `-culture=en` for the child process and checks all three results. No smoke tests are suppressed. Interactive German starts can still reproduce this upstream issue.

The original editor logged a listener on 127.0.0.1:8000 at 08:46:32 UTC. The second process tried the same endpoint at 08:53:58 UTC. The script asks Windows for a free loopback port, passes it through `-ModelContextProtocolPort`, and verifies listener and server startup. A competing bind during startup fails validation. No project, engine or persistent MCP settings changed.

- Repeated RailwaySDKEditor Win64 Development build succeeded (up to date, zero compile actions). The Fab dependency warning remains.
- Concurrent NullRHI editors started MCP on 8000 and 62286. Both exited 0 with 5/5 Railway.Core tests passing, zero test errors or warnings each. The scripted editor log had no error entries. Each scripted run writes a fresh `Report/RailwayCore-<guid>/` with Editor.log and index.json.
- A further live check on port 8000 returned false from Unreal MCP `EditorToolset.EditorAppToolset.IsPIERunning` before automation exited 0.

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

## Build 002 — RailwayDefinitions (verified locally, pending owner review)

2026-12-19 · `feature/build002-definitions` · master at `4a334d2` lacked RailwayCore. The branch includes the Build 001 commits through `402f880` from feature/build001-railwaycore. Review the Build 002 delta against that commit until master catches up.

- Registered RailwayDefinitions in RailwaySDK.uplugin and nine Primary Data Asset types in Config/DefaultGame.ini. Added schema 1, SI fields, soft references, runtime and editor validation, tests and architecture notes. All fixtures are synthetic. No route content, geometry or simulation.
- UE 5.9, MSVC 14.44.35230, Windows SDK 10.0.26100.0. Ran `Build.bat RailwaySDKEditor Win64 Development -Project="<root>/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE`. Succeeded. Engine FabToolset warned about a missing ToolsetRegistry plugin declaration.
- Ran `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeDefinitions` with English culture and NullRHI. Passed 14/14 including five Core regressions and nine definition cases with valid and invalid inputs, IDs and in-memory serialization. The interactive English editor also passed 14/14 via `Automation RunTests Railway.`.
- Unreal MCP created, saved and opened a synthetic Geo asset. WidgetFinder confirmed visible identity, display name, latitude, longitude, heading and datum fields. Reloading its package preserved RailwayGeoDefinition:Smoke002, Synthetic origin and 12.3456789 degrees latitude. Removed the temporary asset. Individual UI inspections of the other eight types were not run.
- Independent railway-qa review led to editor checks for dangling required references and a regression test. Authors must still ensure unique definition IDs across assets of the same type. Next action is owner review of both branch ancestry and the schema.
