# Run from x64 developer PowerShell after both UE 5.9 builds.
$ErrorActionPreference = 'Stop'
$Root = Join-Path (Split-Path $PSScriptRoot -Parent) 'Plugins/RailwaySDK/Intermediate/Build/Win64/x64'
foreach ($Target in 'UnrealEditor/Development','UnrealGame/Shipping') {
    $Path = Join-Path $Root "$Target/RailwayTrack"
    $Flags = Get-Content "$Path/RailwayTrack.Shared.rsp"
    if (!($Flags -match '^/fp:precise$') -or ($Flags -match '^/fp:fast$')) {
        throw "$Target requires precise floating point"
    }
    $Found = $false
    $Objects = @(Get-ChildItem $Path -File -Filter '*.obj')
    if (!$Objects.Count) { throw "Missing $Target object files" }
    foreach ($Object in $Objects) {
        $Symbols = & dumpbin.exe /symbols $Object.FullName
        if ($LASTEXITCODE) { throw "Cannot inspect $Object" }
        if ($Symbols -match 'DrawTrackDebug') { $Found = $true }
    }
    if ($Found -ne ($Target -eq 'UnrealEditor/Development')) {
        throw "Unexpected DrawTrackDebug symbol state in $Target"
    }
    Write-Host "$Target precise, DrawTrackDebug present = $Found"
}
