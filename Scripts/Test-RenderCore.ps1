param([switch]$Network)
# Run in an x64 MSVC developer PowerShell. No Unreal installation required.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Modules = Join-Path $Root 'Plugins/RailwaySDK/Source'
$Track = Join-Path $Modules 'RailwayTrack'
$Files = Get-ChildItem "$Track/Public/TrackCore", "$Track/Private/TrackCore" -Recurse -File
$Render = Join-Path $Modules 'RailwayRendering'
$Shared = Get-ChildItem "$Render/Public/RenderGeometry", "$Render/Private/RenderGeometry" -Recurse -File
$Rules = @(
    'CoreMinimal\.h|\.generated\.h|\b(?:Engine|Misc|HAL|UObject|TrackUnreal|RenderUnreal|MeshDescription|Containers|Templates|Math)[/\\]'
    '\b(?:UObject|FVector\w*|FString|FName|FMath|TArray|TMap|TSharedPtr|TUniquePtr|u?int(?:8|16|32|64))\b'
    '\b(?:UE_LOG|TEXT|checkf?|ensure\w*|UCLASS|USTRUCT|UPROPERTY|UFUNCTION|UENUM|GENERATED_\w+)\s*\('
)
$Forbidden = ($Files + $Shared) | Select-String -CaseSensitive -Pattern $Rules
if ($Forbidden) { throw "Engine dependency in RenderGeometry: $Forbidden" }

Write-Host "RenderGeometry and TrackCore boundary scan passed. MSVC /fp:precise."
$Sources = @(($Files + $Shared) | Where-Object Extension -eq '.cpp' | ForEach-Object FullName)
$Output = Join-Path $Root "Report/RenderCore-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $Output | Out-Null
Push-Location $Output
try {
    & cl.exe /nologo /DRAILWAYTRACK_STANDALONE_TESTS /DRAILWAYRENDERING_STANDALONE_TESTS /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX /Fe:RenderCore.exe `
        "/I$Track/Public" "/I$Track/Private" "/I$Render/Public" "/I$Render/Private" "/I$Modules/RailwayCore/Public" `
        @Sources "$PSScriptRoot/RenderCoreMain.cpp"
    if ($LASTEXITCODE -ne 0) { throw 'RenderCore compilation failed' }
    if ($Network) { & ./RenderCore.exe --network } else { & ./RenderCore.exe }
    if ($LASTEXITCODE -ne 0) { throw 'RenderCore reference tests failed' }
} finally {
    Pop-Location
}
