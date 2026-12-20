# Build 005.1 RailwayGeo reference checks. Runs the Python reference and, when an x64 MSVC developer
# environment (cl.exe) and a UE 5.9 install with the GeoReferencing plugin are available, compares it
# with PROJ through GeoProjProbe.cpp. The probe links the engine's PROJ only for validation; it is not SDK code.
param(
    [Parameter(Mandatory = $true)][string]$WorkDir,   # temporary build directory, e.g. a task folder under the build workspace
    [string]$EngineDir = $env:UE_ENGINE_DIR,            # <UE root>/Engine
    [switch]$UpdateArchive                              # overwrite the tracked Reference/proj_oracle.txt (review the diff)
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
# AGENTS.md workspace rule: temporary build output never goes to the system drive, the user profile or the repository.
$Full = [System.IO.Path]::GetFullPath($WorkDir)
$SysDrive = [System.IO.Path]::GetPathRoot($env:SystemRoot)
if ($Full.StartsWith($SysDrive, [System.StringComparison]::OrdinalIgnoreCase) -or
    ($env:USERPROFILE -and $Full.StartsWith($env:USERPROFILE, [System.StringComparison]::OrdinalIgnoreCase)) -or
    $Full.StartsWith([System.IO.Path]::GetFullPath($Root), [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "WorkDir '$Full' is on the system drive, in the user profile or inside the repository; use the documented build workspace"
}
$Py = Join-Path $Root 'Docs/RailwayGeo/Reference/geo_reference.py'
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$Points = Join-Path $WorkDir 'points.txt'
$Oracle = Join-Path $WorkDir 'proj.txt'

& python -I -B $Py --emit-points $Points
if ($LASTEXITCODE -ne 0) { throw 'emit points failed' }

if (-not $EngineDir -or -not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    Write-Warning 'NOT RUN: PROJ oracle (needs cl.exe in PATH and -EngineDir/UE_ENGINE_DIR)'
    & python -I -B $Py
    exit $LASTEXITCODE
}
$Proj = Join-Path $EngineDir 'Plugins/Runtime/GeoReferencing/Source/ThirdParty/vcpkg-installed/overlay-x64-windows'
Push-Location $WorkDir
try {
    & cl.exe /nologo /std:c++17 /EHsc /O2 /MD /W4 "/I$Proj/include" "$PSScriptRoot/GeoProjProbe.cpp" `
        /Fe:GeoProjProbe.exe /link "/LIBPATH:$Proj/lib" proj.lib sqlite3.lib ole32.lib shell32.lib
    if ($LASTEXITCODE -ne 0) { throw 'GeoProjProbe compilation failed' }
    & ./GeoProjProbe.exe $Points "$Proj/share/proj" | Out-File -Encoding ascii $Oracle
    if ($LASTEXITCODE -ne 0) { throw 'GeoProjProbe failed' }
} finally {
    Pop-Location
}
if ($UpdateArchive) {
    Copy-Item -LiteralPath $Oracle -Destination (Join-Path $Root "Docs/RailwayGeo/Reference/proj_oracle.txt") -Force
    Write-Host 'Archived oracle updated: review the diff of Docs/RailwayGeo/Reference/proj_oracle.txt before committing'
}
& python -I -B $Py --proj-oracle $Oracle
exit $LASTEXITCODE
