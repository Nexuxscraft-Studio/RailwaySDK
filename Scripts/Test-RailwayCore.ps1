# Run after building RailwaySDKEditor Win64 Development.
param([string]$Editor = 'UnrealEditor-Cmd.exe', [switch]$IncludeDefinitions, [switch]$IncludeTrack, [switch]$IncludeRendering, [switch]$IncludeTurnouts)
if ($IncludeRendering -or $IncludeTurnouts) { $IncludeTrack = $true }
if ($IncludeTrack) { $IncludeDefinitions = $true }
$Filter = if ($IncludeDefinitions) { 'Railway.' } else { 'Railway.Core' }

$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Report = Join-Path $Root "Report/RailwayCore-$([guid]::NewGuid())"
$Log = Join-Path $Report 'Editor.log'
New-Item -ItemType Directory -Path $Report | Out-Null

# Ask Windows for a free loopback port. Check the actual bind below as another
# process could claim it between releasing the socket and editor startup.
$Listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
try {
    $Listener.Start()
    $Port = $Listener.LocalEndpoint.Port
} finally {
    $Listener.Stop()
}

# UE 5.9.0 startup smoke tests compare localized messages with English literals.
Write-Host "MCP port $Port, report $Report"
& $Editor "$Root/RailwaySDK.uproject" -unattended -nop4 -NullRHI -nosound -NoSplash `
    -culture=en "-ModelContextProtocolPort=$Port" '-LogCmds=LogAutomationTest Log' `
    "-ExecCmds=Automation RunTests $Filter;Quit" '-TestExit=Automation Test Queue Empty' `
    "-ReportExportPath=$Report" "-abslog=$Log" -stdout

if ($LASTEXITCODE -ne 0) { throw "Editor exited with $LASTEXITCODE. See $Log" }
$Output = Get-Content -LiteralPath $Log -Raw
if ($Output -match ': Error:' -or
    !$Output.Contains("Created new HttpListener on 127.0.0.1:$Port") -or
    !$Output.Contains("Starting MCP server on port $Port ") -or
    !$Output.Contains('LogRailwayCore: RailwayCore runtime loaded')) {
    throw "Editor error or missing startup confirmation. See $Log"
}
foreach ($Smoke in 'FUnifiedErrorTest_CreateErrorMessage', 'FUnifiedErrorTest_CreateErrorMessageWithContext', 'FStructuredLogFormatTest') {
    if (!$Output.Contains("LogAutomationTest: ${Smoke}: Success")) {
        throw "Missing smoke test success for $Smoke. See $Log"
    }
}

$Results = Get-Content -LiteralPath "$Report/index.json" -Raw | ConvertFrom-Json
$Passed = @($Results.tests | Where-Object state -eq Success)
foreach ($Case in 'FrameTimes', 'InvalidInputs', 'Lifecycle', 'Precision', 'Units') {
    if ("Railway.Core.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed test $Case" }
}
if ($IncludeDefinitions) {
    foreach ($Case in 'Route', 'Geo', 'Track', 'TrackRule', 'TrackNetwork', 'Turnout', 'Station', 'Platform', 'Vehicle') {
        if ("Railway.Definitions.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed definition test $Case" }
    }
}
if ($IncludeTrack) {
    foreach ($Case in 'Unreal.Position', 'Unreal.Rotation', 'Unreal.Route', 'Unreal.Schema', 'Debug.J1', 'Projection.Reference') {
        if ("Railway.Track.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed track test $Case" }
    }
    foreach ($Case in 'Reference', 'Validation', 'LongChain', 'ExtremeGrades', 'NonFinite') {
        if ("Railway.Track.Builder.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed builder test $Case" }
    }
    foreach ($Case in 'Reference', 'Sweep', 'Validation') {
        if ("Railway.Track.CantFrame.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed cant/frame test $Case" }
    }
    if (!$Output.Contains('LogRailwayTrack: RailwayTrack runtime loaded')) { throw 'Track module did not start' }
    foreach ($Case in 'Reference', 'Table', 'Inverse', 'Validation', 'Range', 'Precision') {
        if ("Railway.Track.Profile.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed profile test $Case" }
    }
    foreach ($Case in 'ClothoidReviewReference', 'ClothoidReviewCoordinates', 'BoundaryReview') {
        if ("Railway.Track.Review.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed review test $Case" }
    }
    foreach ($Case in 'Reference', 'Continuity', 'Integration') {
        if ("Railway.Track.Clothoid.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed clothoid test $Case" }
    }
    foreach ($Case in 'Reference', 'Small', 'Integration') {
        if ("Railway.Track.Arc.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed arc test $Case" }
    }
    foreach ($Case in 'Reference', 'Boundaries', 'Invalid', 'Lookup') {
        if ("Railway.Track.Straight.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed straight test $Case" }
    }
    foreach ($Case in 'Basis', 'Cant', 'Reverse', 'Quadrature', 'Invalid') {
        if ("Railway.Track.Foundation.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed track test $Case" }
    }
}
if ($IncludeTurnouts) {
    if (!$Output.Contains('LogRailwayTurnouts: RailwayTurnouts runtime loaded')) { throw 'Turnout module did not start' }
    # The list of the program that Test-TurnoutCore.ps1 builds.
    $List = Get-Content -LiteralPath "$Root/Plugins/RailwaySDK/Source/RailwayTurnouts/Private/Tests/TurnoutTestList.h"
    $Cases = @($List | Select-String '^\s*\{"([\w.]+)",' | ForEach-Object { $_.Matches[0].Groups[1].Value })
    if (!$Cases) { throw 'No turnout tests listed' }
    foreach ($Case in $Cases) {
        if ("Railway.Turnouts.$Case" -notin $Passed.fullTestPath) { throw "Missing or failed turnout test $Case" }
    }
}
if ($IncludeRendering) {
    if ('Railway.Rendering.Editor.ProfileImport' -notin $Passed.fullTestPath) { throw 'Missing or failed profile import test' }
    foreach ($Case in 'MODULE-01', 'ACTOR-01', 'ACTOR-02', 'ACTOR-03', 'MESH-01', 'DEF-01', 'ISM-01') {
        if ("Railway.Rendering.RR-UE-$Case" -notin $Passed.fullTestPath) { throw "Missing or failed rendering test $Case" }
    }
}
if ($Passed.Count -ne $Results.tests.Count) { throw "Incomplete suite. See $Report" }
Write-Host "$Filter passed $($Passed.Count) tests. Report $Report"
