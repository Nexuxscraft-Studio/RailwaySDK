param([switch]$Benchmark)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Geo = Join-Path $Root 'Plugins/RailwaySDK/Source/RailwayGeo'
$Output = New-Item -ItemType Directory -Path "$Root/Report/Raster-$([guid]::NewGuid())"
Push-Location $Output
try {
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX "/I$Geo/Public" "$PSScriptRoot/RasterGridMain.cpp" "$Geo/Private/GeoCore/RasterGrid.cpp"
    if ($LASTEXITCODE) { throw 'Raster compilation failed' }
    $Params = @{ FilePath = "$Output/RasterGridMain.exe"; PassThru = $true; NoNewWindow = $true; Wait = $true }
    if ($Benchmark) { $Params.ArgumentList = 'benchmark' }
    $Process = Start-Process @Params
    if ($Process.ExitCode) { throw 'Raster tests failed' }
    Write-Output "Peak working set bytes $($Process.PeakWorkingSet64)"
} finally {
    Pop-Location
}
