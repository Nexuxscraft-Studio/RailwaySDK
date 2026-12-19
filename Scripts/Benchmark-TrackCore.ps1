# Run in an x64 MSVC developer PowerShell. No Unreal installation required.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Modules = Join-Path $Root 'Plugins/RailwaySDK/Source'
$Track = Join-Path $Modules 'RailwayTrack'
$Files = Get-ChildItem "$Track/Public/TrackCore", "$Track/Private/TrackCore" -Recurse -File

$Sources = @($Files | Where-Object Extension -eq '.cpp' | ForEach-Object FullName)
$Output = Join-Path $Root "Report/TrackCore-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $Output | Out-Null
Push-Location $Output
try {
    & cl.exe /nologo /DRAILWAYTRACK_STANDALONE_TESTS /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX /Fe:TrackCore.exe `
        "/I$Track/Public" "/I$Track/Private" "/I$Track/Private/Tests" "/I$Modules/RailwayCore/Public" `
        @Sources "$PSScriptRoot/TrackBenchmark.cpp"
    if ($LASTEXITCODE -ne 0) { throw 'TrackCore compilation failed' }
    & ./TrackCore.exe @args
    if ($LASTEXITCODE -ne 0) { throw 'TrackCore benchmarks failed' }
} finally {
    Pop-Location
}
