# Windows x64. Close only the UnrealWindow owned by the test process.
param([Parameter(Mandatory)][string]$Executable, [Parameter(Mandatory)][string]$UserDirectory)
$ErrorActionPreference = 'Stop'
if (!$env:RAILWAY_GPU_LOCK) { throw 'Uses the graphics card. Start it through Scripts/Invoke-GpuTest.ps1 with powershell.exe as the program.' }
if ([IO.Path]::GetFileName($Executable) -ne 'RailwaySDK-Win64-Shipping.exe') {
    throw 'Use the nested packaged RailwaySDK Shipping executable.'
}
if (-not ('GeoWindows' -as [type])) {
    Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class GeoWindows {
 public delegate bool Callback(IntPtr window,IntPtr l);
 [DllImport("user32.dll")] public static extern bool EnumWindows(Callback callback,IntPtr l);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h,out uint id);
 [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h,StringBuilder name,int n);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h,uint msg,IntPtr w,IntPtr l);
}
"@
}
function Get-GeoWindows([int]$TargetId) {
    $windows = [Collections.Generic.List[object]]::new()
    [void][GeoWindows]::EnumWindows({
        param($handle, $unused)
        [uint32]$owner = 0
        [void][GeoWindows]::GetWindowThreadProcessId($handle, [ref]$owner)
        if ($owner -eq $TargetId) {
            $name = [Text.StringBuilder]::new(256)
            [void][GeoWindows]::GetClassName($handle, $name, 256)
            $windows.Add([pscustomobject]@{ Handle = $handle; ClassName = $name.ToString() })
        }
        return $true
    }, 0)
    $windows
}
$game = Start-Process -FilePath $Executable -WindowStyle Hidden -PassThru -ArgumentList (
    '-windowed -ResX=640 -ResY=360 -unattended -nosound -NoSplash -userdir="' + $UserDirectory + '"')
Write-Host "Started PID $($game.Id)"
$timer = [Diagnostics.Stopwatch]::StartNew()
do {
    if ($game.HasExited) { throw "Early exit $($game.ExitCode)" }
    Start-Sleep -Milliseconds 250
    $windows = @(Get-GeoWindows $game.Id | Where-Object ClassName -eq UnrealWindow)
} until ($windows.Count -eq 1 -or $timer.Elapsed.TotalSeconds -gt 90)
if ($windows.Count -ne 1) { throw "Expected one UnrealWindow for PID $($game.Id)" }
Start-Sleep -Seconds 10
$target = @(Get-GeoWindows $game.Id | Where-Object ClassName -eq UnrealWindow)
if ($game.HasExited -or $target.Count -ne 1 -or $target[0].Handle -ne $windows[0].Handle) {
    throw 'Game window changed during startup'
}
$timer.Restart()
if (![GeoWindows]::PostMessage($target[0].Handle, 0x0010, 0, 0)) { throw 'WM_CLOSE failed' }
if (!$game.WaitForExit(30000)) { throw "Close timeout for PID $($game.Id)" }
Write-Host "WM_CLOSE exit $($game.ExitCode) after $($timer.ElapsedMilliseconds) ms"
if ($game.ExitCode -ne 0) { throw 'Unclean exit' }
