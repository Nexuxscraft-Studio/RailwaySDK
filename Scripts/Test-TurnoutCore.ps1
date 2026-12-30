# Run in an x64 MSVC developer PowerShell. No Unreal installation required.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Modules = Join-Path $Root 'Plugins/RailwaySDK/Source'
$Track = Join-Path $Modules 'RailwayTrack'
$Turnouts = Join-Path $Modules 'RailwayTurnouts'
$Files = Get-ChildItem "$Turnouts/Public/TurnoutCore", "$Turnouts/Private/TurnoutCore" -Recurse -File
$Shared = Get-ChildItem "$Turnouts/Private/Tests" -Recurse -File -Include '*.h','*.inl'
# The rules of Test-TrackCore.ps1, plus the modules that TurnoutCore must not know.
$Rules = @(
    'CoreMinimal\.h|\.generated\.h|\b(?:Engine|Misc|HAL|UObject|TrackUnreal|TurnoutUnreal|RenderGeometry|RenderUnreal|EditCore|GeoCore|Containers|Templates|Math)[/\\]'
    '\b(?:UObject|AActor|FVector\w*|FString|FName|FMath|TArray|TMap|TSharedPtr|TUniquePtr|u?int(?:8|16|32|64))\b'
    '\b(?:UE_LOG|TEXT|checkf?|ensure\w*|UCLASS|USTRUCT|UPROPERTY|UFUNCTION|UENUM|GENERATED_\w+)\s*\('
)
$Forbidden = ($Files + $Shared) | Select-String -CaseSensitive -Pattern $Rules
if ($Forbidden) { throw "Engine dependency in TurnoutCore: $Forbidden" }

$Sources = @(Get-ChildItem "$Track/Private/TrackCore", "$Turnouts/Private/TurnoutCore" -Recurse -File -Filter '*.cpp' | ForEach-Object FullName)
$Output = Join-Path $Root "Report/TurnoutCore-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $Output | Out-Null
Push-Location $Output
try {
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX /MP4 /Fe:TurnoutCore.exe `
        "/I$Track/Public" "/I$Track/Private" "/I$Turnouts/Public" "/I$Turnouts/Private" "/I$Turnouts/Private/Tests" "/I$Modules/RailwayCore/Public" `
        @Sources "$PSScriptRoot/TurnoutCoreMain.cpp"
    if ($LASTEXITCODE -ne 0) { throw 'TurnoutCore compilation failed' }
    & ./TurnoutCore.exe
    if ($LASTEXITCODE -ne 0) { throw 'TurnoutCore reference tests failed' }
    Write-Host "Compared values: $Output\TurnoutCoreValues.csv"
} finally {
    Pop-Location
}
