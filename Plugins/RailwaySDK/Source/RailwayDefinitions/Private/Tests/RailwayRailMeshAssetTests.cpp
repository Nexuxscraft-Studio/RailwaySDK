#include "RailwayVisualDefinitions.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayRailMeshAssetTest, "Railway.Definitions.RailMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayRailMeshAssetTest::RunTest(const FString&)
{
	auto* Asset = NewObject<URailwayRailMeshDefinition>();
	Asset->DefinitionId = TEXT("SYNTH_RoundTrip");
	Asset->DisplayName = FText::FromString(TEXT("Synthetic serialization fixture"));
	Asset->CompiledFormatVersion = Asset->CurrentFormatVersion;
	Asset->ConverterVersion = Asset->CurrentConverterVersion;
	Asset->CompiledDataHash = TEXT("1234");
	auto& Data = Asset->Compiled;
	Data.MaterialSlotNames.Add(FName(TEXT("Steel")));
	Data.MaterialSlotDefaults.AddDefaulted();
	Data.SegmentLength = 1.25;
	Data.SourceSlices = {0.f, 1.25f};
	auto& Lod = Data.Lods.AddDefaulted_GetRef();
	// A single synthetic triangle exercises the storage contract, independent of conversion.
	Lod.Positions = {FVector3f(0,0,0), FVector3f(1.25f,0,0), FVector3f(0,0,1)};
	Lod.Normals.Init(FVector3f(0,-1,0), 3);
	Lod.TangentsAndSigns.Init(FVector4f(1,0,0,-1), 3);
	Lod.SeamFlags = {1,2,1};
	Lod.Colors.Init(FColor(1,2,3,4), 3);
	Lod.UV0.Init(FVector2f(1,2), 3);
	Lod.UV1.Init(FVector2f(3,4), 3);
	Lod.UV2.Init(FVector2f(5,6), 3);
	Lod.Indices = {0,1,2};
	Lod.Sections.Add(FRailwayRailMeshSection{0,3,0});
	TArray<FText> Errors;
	TestTrue(TEXT("Valid mesh fields"), Asset->Validate(Errors));
	TestTrue(TEXT("Registered type"), Asset->GetPrimaryAssetId().PrimaryAssetType ==
		FPrimaryAssetType(TEXT("RailwayRailMeshDefinition")));
	TArray<uint8> Bytes;
	FObjectWriter Writer(Asset, Bytes);
	auto* Copy = NewObject<URailwayRailMeshDefinition>();
	const double Begin = FPlatformTime::Seconds();
	FObjectReader Reader(Copy, Bytes);
	AddInfo(FString::Printf(TEXT("SYNTH_RoundTrip %d bytes, %.3f ms read"), Bytes.Num(),
		1000 * (FPlatformTime::Seconds() - Begin)));
	TestFalse(TEXT("Writer"), Writer.IsError());
	TestFalse(TEXT("Reader"), Reader.IsError());
	const auto& Saved = Copy->Compiled;
	if (!TestEqual(TEXT("Restored LOD count"), Saved.Lods.Num(), 1))
		return false;
	const auto& Restored = Saved.Lods[0];
	TestTrue(TEXT("Converted metadata"), Copy->CompiledDataHash == Asset->CompiledDataHash &&
		Copy->CompiledFormatVersion == Asset->CompiledFormatVersion && Saved.SegmentLength == Data.SegmentLength &&
		Saved.MaterialSlotNames == Data.MaterialSlotNames && Saved.SourceSlices == Data.SourceSlices);
	TestTrue(TEXT("Vertex attributes"), Lod.Positions == Restored.Positions && Lod.Normals == Restored.Normals &&
		Lod.TangentsAndSigns == Restored.TangentsAndSigns && Lod.Colors == Restored.Colors &&
		Lod.UV0 == Restored.UV0 && Lod.UV1 == Restored.UV1 && Lod.UV2 == Restored.UV2);
	TestTrue(TEXT("Topology"), Lod.SeamFlags == Restored.SeamFlags && Restored.Indices == Lod.Indices &&
		Restored.Sections.Num() == 1 && Restored.Sections[0].IndexCount == 3 && Restored.Sections[0].SlotIndex == 0);
	Asset->LateralFieldAxis = ERailwaySignedAxis::NegX;
	TestFalse(TEXT("Repeated axis"), Asset->Validate(Errors));
	Asset->LateralFieldAxis = ERailwaySignedAxis::PosY;
	Lod.Sections[0].SlotIndex = 1;
	TestFalse(TEXT("Invalid slot"), Asset->Validate(Errors));

	auto* Visual = NewObject<URailwayTrackVisualDefinition>();
	Visual->DefinitionId = TEXT("SYNTH_Visual");
	Visual->DisplayName = Asset->DisplayName;
	TestTrue(TEXT("Legacy default"), Visual->RailGeometryMode == ERailwayRailGeometryMode::ProceduralProfile);
	Visual->RailProfile = TSoftObjectPtr<URailwayRailProfileDefinition>(FSoftObjectPath(TEXT("/Game/Railway/SYNTH_Profile.SYNTH_Profile")));
	TestTrue(TEXT("Legacy fields"), Visual->Validate(Errors));
	Visual->RailGeometryMode = ERailwayRailGeometryMode::CustomStaticMesh;
	TestFalse(TEXT("Custom requires mesh"), Visual->Validate(Errors));
	Visual->RailProfile.Reset();
	Visual->RailMesh = TSoftObjectPtr<URailwayRailMeshDefinition>(FSoftObjectPath(TEXT("/Game/Railway/SYNTH_Mesh.SYNTH_Mesh")));
	TestTrue(TEXT("Mesh independent of profile"), Visual->Validate(Errors));
	return true;
}
#endif
