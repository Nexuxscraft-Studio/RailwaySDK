# Run in an x64 MSVC developer PowerShell. No Unreal installation required.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Modules = Join-Path $Root 'Plugins/RailwaySDK/Source'
$Track = Join-Path $Modules 'RailwayTrack'
$Files = Get-ChildItem "$Track/Public/TrackCore", "$Track/Private/TrackCore" -Recurse -File
$Shared = Get-ChildItem "$Track/Private/Tests" -Recurse -File -Include '*.h','*.inl'
$Rules = @(
    'CoreMinimal\.h|\.generated\.h|\b(?:Engine|Misc|HAL|UObject|TrackUnreal|Containers|Templates|Math)[/\\]'
    '\b(?:UObject|FVector\w*|FString|FName|FMath|TArray|TMap|TSharedPtr|TUniquePtr|u?int(?:8|16|32|64))\b'
    '\b(?:UE_LOG|TEXT|checkf?|ensure\w*|UCLASS|USTRUCT|UPROPERTY|UFUNCTION|UENUM|GENERATED_\w+)\s*\('
)
$Forbidden = ($Files + $Shared) | Select-String -CaseSensitive -Pattern $Rules
if ($Forbidden) { throw "Engine dependency in TrackCore: $Forbidden" }

$Sources = @($Files | Where-Object Extension -eq '.cpp' | ForEach-Object FullName)
$Output = Join-Path $Root "Report/TrackCore-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $Output | Out-Null
Push-Location $Output
try {
    & cl.exe /nologo /DRAILWAYTRACK_STANDALONE_TESTS /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX /Fe:TrackCore.exe `
        "/I$Track/Public" "/I$Track/Private" "/I$Track/Private/Tests" "/I$Modules/RailwayCore/Public" `
        @Sources "$PSScriptRoot/TrackPublicContract.cpp" "$PSScriptRoot/TrackCoreMain.cpp"
    if ($LASTEXITCODE -ne 0) { throw 'TrackCore compilation failed' }
    & ./TrackCore.exe
    if ($LASTEXITCODE -ne 0) { throw 'TrackCore reference tests failed' }
} finally {
    Pop-Location
}
