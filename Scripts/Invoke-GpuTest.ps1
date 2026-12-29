<#
Starts one program that uses the graphics card, under a lock for the whole computer. Rules: AGENTS.md, "Test execution and system load".
Waits until no other test holds the lock and no Unreal program with rendering runs. Returns after the program and its children have ended.
After a graphics reset it ends the program, blocks every further GPU test and returns 9. Only the project owner lifts the block (-Unblock).
Other exit codes: 8 blocked or waited too long, 124 timeout, otherwise that of the program. Stop a chain of tests at 8 and 9.

powershell -File Scripts/Invoke-GpuTest.ps1 UnrealEditor-Cmd.exe -Log <log> -CommandLine '<project> -RenderOffscreen -abslog=<log> ...'
#>
param(
    [Parameter(Position = 0)][string]$Program,
    [string]$CommandLine,
    [string]$Log,
    [double]$TimeoutMinutes = 30,
    [double]$WaitMinutes = 120,
    [switch]$Unblock,
    [string]$State = (Join-Path $env:ProgramData 'RailwaySDK')
)
$ErrorActionPreference = 'Stop'
$Block = Join-Path $State 'gpu-blocked.txt'
if ($Unblock) { Remove-Item -LiteralPath $Block -ErrorAction SilentlyContinue; Write-Host 'GPU tests are allowed again.'; exit 0 }
if (!$Program) { throw 'Name the program to start.' }
New-Item -ItemType Directory -Force -Path $State | Out-Null

$Names = '^(UnrealEditor|UnrealGame|RailwaySDK)'
# An unknown command line counts as rendering.
function Get-Rendering { @(Get-CimInstance Win32_Process | Where-Object { $_.Name -match $Names -and $_.CommandLine -notmatch '-nullrhi' }) }
function Stop-IfBlocked {
    if (Test-Path -LiteralPath $Block) { Write-Host "BLOCKED after a graphics reset: $(Get-Content -LiteralPath $Block -Raw)"; exit 8 }
}
function Find-Reset([datetime]$Since) {
    if ($Log -and (Test-Path -LiteralPath $Log) -and (Get-Item -LiteralPath $Log).LastWriteTime -ge $Since) {
        $Hit = Select-String -LiteralPath $Log -Pattern 'DXGI_ERROR_DEVICE_(RESET|REMOVED|HUNG)|GPU crash detected|D3D Device Removed' | Select-Object -First 1
        if ($Hit) { return $Hit.Line.Trim() }
    }
    $Events = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; ProviderName = 'Display'; Id = 4101; StartTime = $Since } -ErrorAction SilentlyContinue) +
        @(Get-WinEvent -FilterHashtable @{ LogName = 'Application'; ProviderName = 'Windows Error Reporting'; Id = 1001; StartTime = $Since } -ErrorAction SilentlyContinue |
            Where-Object { $_.Message -match 'LiveKernelEvent' -and $_.Message -match 'P1: (117|141|1a8|1b8)\b' })
    if ($Events) { return "Windows event $($Events[0].Id) at $($Events[0].TimeCreated): graphics driver timeout" }
}

Stop-IfBlocked
$Mutex = New-Object Threading.Mutex($false, 'Global\RailwaySDK-GPU-Test')
$Held = $false
$Code = 1
$Until = (Get-Date).AddMinutes($WaitMinutes)
try {
    $Told = $false
    while (!$Held) {
        try { $Held = $Mutex.WaitOne(2000) } catch [Threading.AbandonedMutexException] { $Held = $true }
        if (!$Held -and !$Told) { Write-Host 'Waiting: another GPU test holds the lock.'; $Told = $true }
        if (!$Held -and (Get-Date) -gt $Until) { Write-Host 'Waited too long for the lock.'; exit 8 }
    }
    $Told = $false
    while ($Other = Get-Rendering) {
        if (!$Told) { Write-Host "Waiting for: $(($Other | ForEach-Object { "$($_.Name) ($($_.ProcessId))" }) -join ', ')"; $Told = $true }
        if ((Get-Date) -gt $Until) { Write-Host 'Waited too long for a running Unreal program.'; exit 8 }
        Start-Sleep -Seconds 3
    }
    Stop-IfBlocked # the test before this one may have caused it

    $Start = @{ FilePath = $Program; PassThru = $true; NoNewWindow = $true }
    if ($CommandLine) { $Start.ArgumentList = $CommandLine }
    $env:RAILWAY_GPU_LOCK = $PID
    $Began = Get-Date
    $Process = Start-Process @Start
    $null = $Process.Handle # keeps the exit code
    $Family = @{ [int]$Process.Id = $true }
    while ($true) {
        # Only processes younger than this start: Windows uses numbers again.
        $Now = @(Get-CimInstance Win32_Process | Where-Object { $_.CreationDate -ge $Began.AddSeconds(-1) })
        do { # children, also of a parent that has ended
            $New = @($Now | Where-Object { !$Family.ContainsKey([int]$_.ProcessId) -and $Family.ContainsKey([int]$_.ParentProcessId) })
            foreach ($P in $New) { $Family[[int]$P.ProcessId] = $true }
        } while ($New)
        # Services for shaders and traces stay by design and do not render.
        $Alive = @($Now | Where-Object { $Family.ContainsKey([int]$_.ProcessId) -and ($_.ProcessId -eq $Process.Id -or $_.Name -match $Names) })
        $Reset = Find-Reset $Began
        if ($Reset) { Set-Content -LiteralPath $Block -Encoding utf8 -Value "$(Get-Date -Format s) $Program $Reset Log: $Log" }
        $Late = (Get-Date) -gt $Began.AddMinutes($TimeoutMinutes)
        if ($Reset -or ($Late -and $Alive)) {
            foreach ($P in $Alive) { Stop-Process -Id $P.ProcessId -Force -ErrorAction SilentlyContinue }
            if ($Reset) { Write-Host "GRAPHICS RESET, stop the whole chain: $Reset"; $Code = 9 }
            else { Write-Host "Ended after $TimeoutMinutes minutes."; $Code = 124 }
            break
        }
        if (!$Alive) { $Process.WaitForExit(); $Code = $Process.ExitCode; break }
        Start-Sleep -Seconds 2
    }
    $Quiet = (Get-Date).AddSeconds(60)
    while ((Get-Rendering) -and (Get-Date) -lt $Quiet) { Start-Sleep -Seconds 1 }
} finally {
    if ($Held) { $Mutex.ReleaseMutex() }
    $Mutex.Dispose()
}
exit $Code
