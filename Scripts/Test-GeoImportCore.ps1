# Standalone build and test of the engine-free RailwayGeoImport ImportCore (Build 005.4).
# Run from a Visual Studio x64 developer shell. -EngineDir enables the raw DEFLATE
# path through the engine's zlib (the archive is linked only into this test binary).
param([string]$Compiler = 'cl.exe', [string]$EngineDir = '')
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Modules = Join-Path $Root 'Plugins/RailwaySDK/Source'
$Import = Join-Path $Modules 'RailwayGeoImport'
$Geo = Join-Path $Modules 'RailwayGeo'
$Core = @(Get-ChildItem "$Import/Public/ImportCore", "$Import/Private/ImportCore" -Recurse -File)
$Main = Get-Item "$PSScriptRoot/GeoImportCoreMain.cpp"
$Rules = @(
    'CoreMinimal\.h|\.generated\.h|\b(?:Engine|Misc|HAL|UObject|GeoUnreal|Containers|Templates|Math)[/\\]'
    '\b(?:UObject|FBox\w*|FVector\w*|FString|FName|FMath|TArray|TMap|TSharedPtr|TUniquePtr|u?int(?:8|16|32|64))\b'
    '\b(?:UE_LOG|TEXT|checkf?|ensure\w*|UCLASS|USTRUCT|UPROPERTY|UFUNCTION|UENUM|GENERATED_\w+)\s*\('
)
$Forbidden = ($Core + $Main) | Select-String -CaseSensitive -Pattern $Rules
if ($Forbidden) { throw "Engine dependency in ImportCore: $Forbidden" }

$Sources = @($Core | Where-Object Extension -eq '.cpp' | ForEach-Object FullName)
$Sources += @(Get-ChildItem "$Geo/Private/GeoCore" -Filter *.cpp | ForEach-Object FullName)
$Extra = @('/DRAILWAY_TEST_ZLIB=0')
$Libs = @()
if ($EngineDir) {
    $Zlib = Join-Path $EngineDir 'Source/ThirdParty/zlib/1.3'
    if (-not (Test-Path "$Zlib/include/zlib.h")) { throw "zlib not found under $Zlib" }
    $Extra = @('/DRAILWAY_TEST_ZLIB=1', "/I$Zlib/include")
    $Libs = @("$Zlib/lib/Win64/Release/zlibstatic.lib")
}
$Output = Join-Path $Root "Report/GeoImportCore-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $Output | Out-Null
Push-Location $Output
try {
    & $Compiler /nologo /DRAILWAYGEO_STANDALONE_TESTS /std:c++20 /utf-8 /EHsc /MD /O2 /fp:precise /W4 /WX /Fe:GeoImportCore.exe `
        @Extra "/I$Import/Public" "/I$Import/Private" "/I$Geo/Public" "/I$Modules/RailwayCore/Public" `
        @Sources $Main.FullName @Libs
    if ($LASTEXITCODE -ne 0) { throw 'ImportCore compilation failed' }
    & python -I -B "$PSScriptRoot/GenerateVectorFixtures.py" --check
    if ($LASTEXITCODE -ne 0) { throw 'Fixtures differ from the generator' }
    & ./GeoImportCore.exe "$Root/Plugins/RailwaySDK/Tests/GeoVector"
    if ($LASTEXITCODE -ne 0) { throw 'ImportCore tests failed' }
} finally {
    Pop-Location
}
