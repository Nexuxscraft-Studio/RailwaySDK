# Run from a Visual Studio developer shell for the desired architecture.
param([string]$Compiler = 'cl.exe')
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Modules = Join-Path $Root 'Plugins/RailwaySDK/Source'
$Geo = Join-Path $Modules 'RailwayGeo'
$Files = Get-ChildItem "$Geo/Public/GeoCore", "$Geo/Private/GeoCore" -Recurse -File
$Shared = Get-Item "$PSScriptRoot/GeoCoreMain.cpp"
$Rules = @(
    'CoreMinimal\.h|\.generated\.h|\b(?:Engine|Misc|HAL|UObject|GeoUnreal|Containers|Templates|Math)[/\\]'
    '\b(?:UObject|FBox\w*|FVector\w*|FString|FName|FMath|TArray|TMap|TSharedPtr|TUniquePtr|u?int(?:8|16|32|64))\b'
    '\b(?:UE_LOG|TEXT|checkf?|ensure\w*|UCLASS|USTRUCT|UPROPERTY|UFUNCTION|UENUM|GENERATED_\w+)\s*\('
)
$Forbidden = ($Files + $Shared) | Select-String -CaseSensitive -Pattern $Rules
if ($Forbidden) { throw "Engine dependency in GeoCore: $Forbidden" }

$Sources = @($Files | Where-Object Extension -eq '.cpp' | ForEach-Object FullName)
$Output = Join-Path $Root "Report/GeoCore-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $Output | Out-Null
Push-Location $Output
try {
    & $Compiler /nologo /DRAILWAYGEO_STANDALONE_TESTS /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX /Fe:GeoCore.exe `
        "/I$Geo/Public" "/I$Geo/Private" "/I$Geo/Private/Tests" "/I$Modules/RailwayCore/Public" `
        @Sources "$PSScriptRoot/GeoCoreMain.cpp"
    if ($LASTEXITCODE -ne 0) { throw 'GeoCore compilation failed' }
    $Ref = "$Root/Docs/RailwayGeo/Reference"
    & python -I -B "$Ref/geo_reference.py" --emit-points points.txt
    if ($LASTEXITCODE -ne 0) { throw 'Reference input generation failed' }
    & ./GeoCore.exe points.txt "$Ref/proj_oracle.txt" samples.txt
    if ($LASTEXITCODE -ne 0) { throw 'GeoCore reference tests failed' }
    Write-Output (Join-Path $Output 'samples.txt')
} finally {
    Pop-Location
}
