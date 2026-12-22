param([switch]$Benchmark)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Geo = Join-Path $Root 'Plugins/RailwaySDK/Source/RailwayGeo'
$Output = New-Item -ItemType Directory -Path "$Root/Report/Raster-$([guid]::NewGuid())"
Push-Location $Output
try {
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX "/I$Geo/Public" "$PSScriptRoot/RasterGridMain.cpp" "$Geo/Private/GeoCore/RasterGrid.cpp" "$Geo/Private/GeoCore/RouteFrame.cpp"
    if ($LASTEXITCODE) { throw 'Raster compilation failed' }
    $Params = @{ FilePath = "$Output/RasterGridMain.exe"; PassThru = $true; NoNewWindow = $true }
    if ($Benchmark) { $Params.ArgumentList = 'benchmark' }
    $Process = Start-Process @Params
    $Peak = 0
    while (!$Process.WaitForExit(20)) {
        $Process.Refresh()
        $Peak = [Math]::Max([long]$Peak,[long]$Process.PeakWorkingSet64)
    }
    if ($Process.ExitCode) { throw 'Raster tests failed' }
    if ($Peak) { Write-Output "Observed peak working set bytes $Peak" }
} finally {
    Pop-Location
}
