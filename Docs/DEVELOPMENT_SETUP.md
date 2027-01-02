# Development setup — Linux and Windows

Owner decision, 2027-01-02: develop primarily on native Linux x64; keep Windows x64 as a target. Unreal Engine 5.9.0, C++20 and the numbered feature roadmap are unchanged. The SDK remains MIT-licensed; the Selketalbahn Simulator remains a separate closed-source consumer.

## Reference development configuration (owner-reported)

| Component | Configuration |
|---|---|
| OS | Kubuntu 26.04 LTS |
| Engine / compiler | UE 5.9.0 native Linux, Clang 20.1.8 |
| CPU / memory | AMD Ryzen 7 5800X, 64 GB RAM |
| GPU | AMD Radeon RX 9070 XT, 16 GB VRAM |
| Graphics stack | AMDGPU, Mesa 26.2.4, RADV/Vulkan |
| Kernel | 7.0.0-56-generic |
| IDE | Visual Studio Code |
| Project storage | Existing NTFS volume (owner's current local arrangement) |

These are development-machine details, not minimum or required specifications. Use Unreal's compatible toolchain for the installed engine. Set paths locally; no username, mount path or drive letter belongs in SDK settings. Check case-sensitive filenames/includes, executable permissions, symlink support, remaining space, and mount availability. Keep backups of project assets and uncommitted changes. A different filesystem may be chosen by the owner; do not migrate or format a volume as part of a build.

## Native Linux — build and open

Install Git and Git LFS and the native Linux Unreal distribution with its compatible compiler/toolchain. Clone or use a clean existing checkout. Use a separate owner-approved worktree for feature development. Before building, close the project editor and check the branch, free disk space and available memory. Set the following shell variables to actual local paths (example placeholders only).

```bash
export UE_ROOT="/path/to/Linux_Unreal_Engine_5.9.0"
export SDK_ROOT="/path/to/RailwaySDK"
cd "$SDK_ROOT"
git status --short --branch
test -f "$SDK_ROOT/RailwaySDK.uproject" || exit 1
test -x "$UE_ROOT/Engine/Build/BatchFiles/Linux/Build.sh" || exit 1

"$UE_ROOT/Engine/Build/BatchFiles/Linux/Build.sh" \
  RailwaySDKEditor Linux Development \
  "-Project=$SDK_ROOT/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE
```

Use the engine's native editor, not Wine or a Windows binary. With the owner's approval and no other rendering Unreal instance running:

```bash
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor" "$SDK_ROOT/RailwaySDK.uproject"
```

These command examples are for reproduction; they have not been independently executed on the owner's installed engine by the author of this maintenance change. If a binary or argument differs, verify the local installation and report it rather than changing engine source or suppressing warnings.

## Windows — retained workflow

Install the native Unreal Windows distribution and the compatible MSVC build tools. Use the existing PowerShell scripts on Windows. Set local paths in PowerShell, not product code.

```powershell
$UE_ROOT = 'X:\path\to\UE_5.9'
$SDK_ROOT = 'X:\path\to\RailwaySDK'
Set-Location -LiteralPath $SDK_ROOT
git status --short --branch
& "$UE_ROOT\Engine\Build\BatchFiles\Build.bat" RailwaySDKEditor Win64 Development "-Project=$SDK_ROOT\RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE
```

Follow [AGENTS.md](../AGENTS.md) for temporary worktrees, GPU tests, independent review and handoff. Keep the existing Windows toolchain scripts; Linux compatibility is not a reason to remove them.

## Validation

Start with the exact source revision and record the compiler/build result. Run targeted engine-free mathematics tests and targeted NullRHI tests before expanding coverage. Existing MSVC/PowerShell test launchers are not assumed to be Linux-native. A Linux equivalent must preserve their reference comparisons, expected test inventory and failure checks; no blanket relaxation of test tolerances.

Example of a Linux headless automation invocation after building, on an isolated test project with a clean, unique report directory. Verify the selected test filter against the current source; use `Railway.Core` for the first smoke and other relevant suites later. If `UnrealEditor-Cmd` is available, prefer it for unattended runs.

```bash
EDITOR="$UE_ROOT/Engine/Binaries/Linux/UnrealEditor"
if [ -x "$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" ]; then
  EDITOR="$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd"
fi
mkdir -p "$SDK_ROOT/Saved" || exit 1
REPORT="$(mktemp -d "$SDK_ROOT/Saved/RailwayLinuxTests.XXXXXXXX")" || exit 1
"$EDITOR" "$SDK_ROOT/RailwaySDK.uproject" \
  -unattended -nop4 -NullRHI -nosound -NoSplash -culture=en \
  '-ExecCmds=Automation RunTests Railway.Core;Quit' \
  '-TestExit=Automation Test Queue Empty' \
  "-ReportExportPath=$REPORT" "-abslog=$REPORT/Editor.log" -stdout
status=$?
printf 'Editor exit: %s; report: %s\n' "$status" "$REPORT"
[ "$status" -eq 0 ] || exit "$status"
```

Ensure any MCP listener is disabled or assigned a unique verified port before parallel processes. Exit status alone is not a pass: inspect the log and exported automation results for every expected test, failures, skipped checks and startup errors. Do not run asset-writing tests simultaneously against the same project even with NullRHI. Some graphical tests require a real editor window and must stay separately identified as NOT RUN in headless mode.

### GPU safety

Only one rendering Unreal Editor or packaged game at a time across the owner and all agents, even across project copies. On Windows continue using `Scripts/Invoke-GpuTest.ps1`. On Linux, automated GPU chains are deferred until a shared native lock and graphics-reset stop mechanism have been implemented and validated. Owner-approved exclusive manual smoke checks are allowed; never run one while any other Unreal rendering instance is active. Stop all further test launches on Vulkan device loss, graphics reset or an unexpected black screen, retain logs (including readable kernel journal), and let the owner decide when testing resumes. No automatic retry. See AGENTS.md for the full rules.

## Migration status

The following checks are reported by the owner from a local Linux checkout after the three small C++ compatibility corrections. Its exact source revision and raw evidence are not yet supplied.

| Check | State |
|---|---|
| Native Linux x64 Development Editor | Passed (owner report) |
| Incremental compile | 8/8 actions, 49.90 s (owner report) |
| Native editor launch and existing level open | Passed (owner report) |
| Terrain, track geometry/rendering and interactive laying | Passed (owner report) |
| Invalid track segment rejection | Passed for the tested case (owner report) |
| Full Linux automation and standalone test launcher parity | Pending |
| Linux Shipping, cook and packaging | Pending |
| Windows regression after compatibility edits | Pending |
| Linux shared GPU-test wrapper | Pending |

The maintenance PR reproduces the reported source changes: bind the FKey loop as a const reference, cast the two Algo::CountIf results passed to FText::Format to int64, and rename the conflicting EHandle alias to ETrackHandleKind. It makes no claim of an independently replicated build or platform-equivalent outputs. These corrections are editor-side only. Validate on a clean revision, keep the already agreed turnout integration review separate, and continue the existing build sequence after owner approval.
