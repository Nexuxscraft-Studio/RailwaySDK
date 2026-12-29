param([string]$Editor = 'UnrealEditor-Cmd.exe', [switch]$Instances, [switch]$ImportInstances)
$ErrorActionPreference = 'Stop'
if (!$env:RAILWAY_GPU_LOCK) { throw 'Uses the graphics card. Start it through Scripts/Invoke-GpuTest.ps1 with powershell.exe as the program.' }
$Root = Split-Path $PSScriptRoot -Parent
$Report = Join-Path $Root "Report/RailwayGPU-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $Report | Out-Null
$Listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
try {
    $Listener.Start()
    $Port = $Listener.LocalEndpoint.Port
} finally {
    $Listener.Stop()
}
Write-Host "MCP port $Port, report $Report"
$Extra = @()
$Filter = 'RailwayGPU.Capture+RailwayPIE.Preview'
$Cases = @('RailwayGPU.Capture.RR-GPU-01','RailwayPIE.Preview.RR-UE-PIE-01')
if ($Instances -or $ImportInstances) {
    $Extra = @('-RailwayIsolatedFixture', '-RailwayInstances')
    if ($ImportInstances) {
        $Filter = 'RailwayFixture.Import'
        $Cases = @($Filter)
    }
}
& $Editor "$Root/RailwaySDK.uproject" /Engine/Maps/Entry @Extra -unattended -nop4 -nosound -NoSplash -windowed -ResX=1280 -ResY=720 `
    -culture=en "-ModelContextProtocolPort=$Port" '-LogCmds=LogAutomationTest Log' `
    "-ExecCmds=Automation RunTests $Filter;Quit" '-TestExit=Automation Test Queue Empty' `
    "-ReportExportPath=$Report" "-abslog=$Report/Editor.log" -stdout
if ($LASTEXITCODE -ne 0) { throw "Editor exited with $LASTEXITCODE. See $Report" }
$Results = Get-Content -LiteralPath "$Report/index.json" -Raw | ConvertFrom-Json
$Passed = @($Results.tests | Where-Object state -eq Success)
foreach ($Case in $Cases) {
    if ($Case -notin $Passed.fullTestPath) { throw "Missing or failed test $Case. See $Report" }
}
if ($Instances -and !$ImportInstances) {
    foreach ($View in 'RailHeight','Section','Curve','MultiChunk','CantPositive','CantNegative','MetreLeft-StandardRight') {
        $Capture = Get-Item -LiteralPath "$Root/Saved/RailwayGPU/BED-$View.png"
        if ($Capture.Length -eq 0) { throw "Empty trackbed capture $View" }
        Copy-Item -LiteralPath $Capture.FullName -Destination $Report
    }
}
