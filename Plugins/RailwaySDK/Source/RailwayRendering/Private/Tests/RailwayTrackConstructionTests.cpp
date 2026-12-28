#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "RailwayTrackFixtures.h"
#include "Materials/Material.h"
#include "UObject/UObjectGlobals.h"

namespace RailwayConstructionTests
{
using namespace RailwayTrackFixtures;

struct FConstruction
{
	URailwayTrackVisualDefinition* Visual = RailwayVisualTests::MakeVisual();
	URailwayTrackbedDefinition* Bed = Visual->Trackbed.Get();
	UMaterial* Material = NewObject<UMaterial>();

	FConstruction()
	{
		Bed->Materials = {Material, Material};
		Bed->Datum = ERailwayTrackbedDatum::RunningSurface;
	}
};

FConstruction Ballast(double Top)
{
	FConstruction C;
	C.Bed->Form = ERailwayTrackbedForm::Ballast;
	C.Bed->TopWidthLeftMeters = C.Bed->TopWidthRightMeters = Top;
	C.Bed->TopHeightMeters = -.15;
	C.Bed->DepthMeters = .5;
	C.Bed->SideSlopeLeft = C.Bed->SideSlopeRight = 1.5;
	return C;
}

FConstruction Slab()
{
	FConstruction C;
	C.Bed->Form = ERailwayTrackbedForm::Slab;
	C.Bed->TopWidthLeftMeters = C.Bed->TopWidthRightMeters = 1.4;
	C.Bed->TopHeightMeters = -.15;
	C.Bed->DepthMeters = .3;
	return C;
}

void AddChange(FRailwayStoredTrack& Track, double Station, URailwayTrackVisualDefinition* Visual, double Blend = 0)
{
	auto& Change = Track.VisualChanges.AddDefaulted_GetRef();
	Change.StationMeters = Station;
	Change.Visual = Visual;
	Change.BlendMeters = Blend;
}

/** Rails and trackbed of each chunk, by the station at which it starts. */
TMap<double, UStaticMeshComponent*> Chunks(const ARailwayTrackActor& Actor)
{
	TMap<double, UStaticMeshComponent*> Result;
	TInlineComponentArray<UStaticMeshComponent*> Parts(&Actor);
	for (auto* Part : Parts)
	{
		if (Part->IsA<UInstancedStaticMeshComponent>() || !Part->GetStaticMesh()) continue;
		const int32 Index = Actor.Render->FindChunkForComponent(Part);
		if (Actor.Render->GetChunks().IsValidIndex(Index)) Result.Add(Actor.Render->GetChunks()[Index].S0.Value, Part);
	}
	return Result;
}

/** Chunks of Before that are still the same component in the same place. */
int32 Kept(const TMap<double, UStaticMeshComponent*>& Before, const TMap<double, UStaticMeshComponent*>& After)
{
	int32 Count = 0;
	for (const auto& Pair : Before) Count += After.FindRef(Pair.Key) == Pair.Value;
	return Count;
}

/** Instances of a chunk must lie within it. */
bool InstancesFit(const ARailwayTrackActor& Actor)
{
	TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(&Actor);
	for (auto* Part : Parts)
	{
		const int32 Index = Actor.Render->FindChunkForComponent(Part);
		if (!Actor.Render->GetChunks().IsValidIndex(Index)) return false;
		const auto& C = Actor.Render->GetChunks()[Index];
		for (int32 I = 0; I < Part->GetInstanceCount(); ++I)
		{
			FTransform At;
			Part->GetInstanceTransform(I, At);
			const double X = (At * Part->GetRelativeTransform()).GetLocation().X / 100;
			if (X < C.S0.Value - .1 || X > C.S1.Value + .1) return false;
		}
	}
	return true;
}

void Edited(UObject& Definition)
{
	FPropertyChangedEvent Event(nullptr);
	Definition.PostEditChangeProperty(Event);
}

/** As the next frames do it. */
void Refresh(ARailwayTrackActor& Actor)
{
	Actor.Invalidate();
	Actor.Update();
}

int32 Rebuilt(const ARailwayTrackActor& Actor) { return Actor.Render->GetRebuiltMeshCount(); }
}

using namespace RailwayConstructionTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionRangeTest, "Railway.Rendering.Constructions.Ranges", TestFlags)
bool FRailwayConstructionRangeTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto Gravel = Ballast(1.5), Wide = Ballast(2), Solid = Slab();
	Solid.Visual->SleeperSpacingMeters = .6;
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	auto& Track = AddTrack(*Asset, TEXT("A"), 0, 2000, Gravel.Visual);
	AddChange(Track, 510, Solid.Visual);
	AddChange(Track, 1090, Gravel.Visual);
	AddChange(Track, 1500, Wide.Visual, 20);
	Asset->MarkChanged();
	auto* Actor = Show(*World, *Asset, TEXT("A"));
	TestTrue(TEXT("Shown: ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty() && Actor->Render->GetState() == ERailwayRenderState::Ready);
	auto Before = Chunks(*Actor);
	TestEqual(TEXT("Chunks of all constructions are there"), Before.Num(), Actor->Render->GetChunks().Num());
	TestTrue(TEXT("Every change is a border"), Before.Contains(510) && Before.Contains(1090) && Before.Contains(1500));
	const auto MaterialAt = [&](double Station) { return Chunks(*Actor).FindChecked(Station)->GetMaterial(2); };
	TestTrue(TEXT("Every part has its own material"), MaterialAt(0) == Gravel.Material && MaterialAt(510) == Solid.Material && MaterialAt(1090) == Gravel.Material && MaterialAt(1500) == Wide.Material);
	const double SlabArea = 2.8 * .3, BallastArea = (3 + 4.5) / 2 * .5;
	TestEqual(TEXT("Both beds are closed at the change to a slab"), EndFace(*Actor, 510), BallastArea - SlabArea, 1e-3);
	TestEqual(TEXT("Both beds are closed behind the slab"), EndFace(*Actor, 1090), SlabArea - BallastArea, 1e-3);
	TestEqual(TEXT("Nothing inside a transition"), EndFace(*Actor, 1500), 0., 1e-9);
	TestTrue(TEXT("Instances belong to their chunks"), InstancesFit(*Actor));
	const auto All = Sleepers(*Actor);
	for (int32 I = 1; I < All.Num(); ++I)
		if (All[I] - All[I - 1] < .32 || All[I] - All[I - 1] > .976)
		{
			AddError(FString::Printf(TEXT("Sleepers at %.3f and %.3f m"), All[I - 1], All[I]));
			break;
		}

	// Moving a border: only what lies beside it, also when the number of chunks changes.
	for (const double Station : {512., 590., 640., 510.})
	{
		Asset->FindTrack(TEXT("A"))->VisualChanges[0].StationMeters = Station;
		Asset->MarkChanged();
		Actor->Update();
		const auto After = Chunks(*Actor);
		TestTrue(FString::Printf(TEXT("Border at %.0f m: %d chunks built, %d of %d kept"), Station, Rebuilt(*Actor), Kept(Before, After), Before.Num()),
			Rebuilt(*Actor) >= 2 && Rebuilt(*Actor) <= 4 && Kept(Before, After) >= Before.Num() - 4 && After.Num() == Actor->Render->GetChunks().Num());
		TestTrue(TEXT("Instances follow their chunks"), InstancesFit(*Actor));
		Before = After;
	}

	// Another spacing: no rails.
	Solid.Visual->SleeperSpacingMeters = .55;
	Edited(*Solid.Visual);
	Refresh(*Actor);
	TestEqual(TEXT("A new spacing builds no rails"), Rebuilt(*Actor), 0);
	TestTrue(FString::Printf(TEXT("Only sleepers of this part: %d chunks"), Actor->Render->GetRebuiltInstanceCount()), Actor->Render->GetRebuiltInstanceCount() >= 3 && Actor->Render->GetRebuiltInstanceCount() <= 5);
	TestEqual(TEXT("All components are kept"), Kept(Before, Chunks(*Actor)), Before.Num());
	TestTrue(TEXT("The new sleepers belong to their chunks"), InstancesFit(*Actor) && Sleepers(*Actor).Num() > All.Num());

	// A changed definition: only its part and the faces beside it.
	Solid.Bed->DepthMeters = .2;
	Edited(*Solid.Bed);
	Refresh(*Actor);
	TestTrue(FString::Printf(TEXT("A thinner slab builds %d chunks"), Rebuilt(*Actor)), Rebuilt(*Actor) >= 3 && Rebuilt(*Actor) <= 5);
	TestEqual(TEXT("The slab is thinner"), EndFace(*Actor, 510), BallastArea - 2.8 * .2, 1e-3);

	// Nothing changed: nothing is built.
	const auto Generation = Actor->Render->GetGenerationId();
	Asset->MarkChanged();
	Actor->Update();
	TestEqual(TEXT("A revision without a change does nothing"), Actor->Render->GetGenerationId(), Generation);

	// All changes away: the same as one construction from the start.
	Asset->FindTrack(TEXT("A"))->VisualChanges.Reset();
	Asset->MarkChanged();
	Actor->Update();
	TestEqual(TEXT("One construction again"), Actor->Render->GetChunks().Num(), 10);
	TestEqual(TEXT("Its components"), Chunks(*Actor).Num(), 10);
	TestTrue(TEXT("Its material"), MaterialAt(600) == Gravel.Material);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionFallbackTest, "Railway.Rendering.Constructions.Fallback", TestFlags)
bool FRailwayConstructionFallbackTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	AddExpectedMessagePlain(TEXT("simple rails are shown"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	auto Gravel = Ballast(1.5), Solid = Slab();
	Solid.Visual->Rename(TEXT("SYNTH_OtherGauge"));
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	auto& Track = AddTrack(*Asset, TEXT("A"), 0, 900, Gravel.Visual);
	AddChange(Track, 300, Solid.Visual);
	AddChange(Track, 600, Gravel.Visual);
	Asset->MarkChanged();
	auto* Actor = Show(*World, *Asset, TEXT("A"));
	const auto Before = Chunks(*Actor);
	const auto Sections = [&](double Station) { return Chunks(*Actor).FindChecked(Station)->GetStaticMesh()->GetStaticMaterials().Num(); };
	TestTrue(TEXT("Shown: ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty() && Sections(300) == 4);
	const auto Check = [&](const TCHAR* What)
	{
		TestTrue(FString(What) + TEXT(": the report names the asset: ") + Actor->GetProblem(), Actor->GetProblem().Contains(TEXT("SYNTH_OtherGauge")) && Actor->GetProblem().Contains(TEXT("simple rails are shown")));
		TestTrue(FString(What) + TEXT(": simple rails in this part, everything else stays"), Sections(300) == 1 && Sections(0) == 4 && Sections(600) == 4);
		TestEqual(FString(What) + TEXT(": the bed before it is closed"), EndFace(*Actor, 300), (3 + 4.5) / 2 * .5, 1e-3);
		for (double X : Sleepers(*Actor))
			if (X > 300 && X < 600)
			{
				AddError(FString(What) + TEXT(": simple rails have no sleepers"));
				break;
			}
		const auto After = Chunks(*Actor);
		TestTrue(FString(What) + TEXT(": far chunks are kept"), After.FindRef(0) == Before.FindRef(0) && After.FindRef(800) == Before.FindRef(800));
	};
	Solid.Visual->NominalGaugeMeters = 1.435;
	Edited(*Solid.Visual);
	Refresh(*Actor);
	Check(TEXT("Another gauge"));
	Solid.Visual->NominalGaugeMeters = 1;
	Edited(*Solid.Visual);
	Refresh(*Actor);
	TestTrue(TEXT("The right gauge is shown again: ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty() && Sections(300) == 4);
	Solid.Visual->RenderSettings.MaxVerticesPerChunk = 100;
	Edited(*Solid.Visual);
	Refresh(*Actor);
	Check(TEXT("A budget that is too small"));
	Asset->FindTrack(TEXT("A"))->VisualChanges[0].Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(TEXT("/Game/NotThere/SYNTH_OtherGauge.SYNTH_OtherGauge")));
	Asset->MarkChanged();
	Actor->Update();
	Check(TEXT("A missing asset"));
	Asset->FindTrack(TEXT("A"))->VisualChanges[0].Visual = nullptr;
	Asset->MarkChanged();
	Actor->Update();
	TestTrue(TEXT("Simple rails can be chosen: ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty() && Sections(300) == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionExtremeTest, "Railway.Rendering.Constructions.ExtremeGeometry", TestFlags)
bool FRailwayConstructionExtremeTest::RunTest(const FString&)
{
	// No limit for radius or gradient: a result, or a report that names the reason, but the track never disappears.
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	AddExpectedMessagePlain(TEXT("simple rails are shown"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	auto Narrow = Ballast(.9), Wide = Ballast(1.5), Solid = Slab();
	for (const double Radius : {1., 5., 100.})
		for (const double Gradient : {0., .05, .49})
			for (const double Cant : {-.15, .15})
			{
				const FString Name = FString::Printf(TEXT("Radius %g m, gradient %g, cant %g m"), Radius, Gradient, Cant);
				auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
				auto& Track = AddTrack(*Asset, TEXT("A"), 0, 10, Narrow.Visual);
				const double Turn = FMath::Min(Radius * UE_DOUBLE_PI, 30.), Length = 20 + Turn;
				auto& D = Track.Data;
				for (int32 I = 0; I < 2; ++I)
				{
					auto& E = D.HorizontalElements.AddDefaulted_GetRef();
					E.ElementId = FGuid::NewGuid();
					E.LengthMeters = I ? 10 : Turn;
					if (I) continue;
					E.Type = ERailwayHorizontalElementType::Arc;
					E.StartCurvaturePerMeter = E.EndCurvaturePerMeter = 1 / Radius;
				}
				D.ProfilePoints[1].StationMeters = Length;
				D.ProfilePoints[1].ElevationMeters = Length * Gradient;
				D.CantPoints[0].CantMeters = D.CantPoints[1].CantMeters = Cant;
				D.CantPoints[1].StationMeters = Length;
				AddChange(Track, 5, Wide.Visual, 3);
				AddChange(Track, 10 + Turn / 2, Solid.Visual);
				AddChange(Track, 15 + Turn, Narrow.Visual);
				Asset->MarkChanged();
				const auto Before = Asset->Tracks[0].Data;
				auto* Actor = Show(*World, *Asset, TEXT("A"));
				TestTrue(Name + TEXT(": shown"), Actor->Render->GetState() == ERailwayRenderState::Ready && Actor->Render->GetActiveChunkCount() > 0);
				if (!Actor->GetProblem().IsEmpty()) AddInfo(Name + TEXT(": ") + Actor->GetProblem());
				if (Radius == 100) TestTrue(Name + TEXT(": complete"), Actor->GetProblem().IsEmpty());
				TestTrue(Name + TEXT(": geometry"), FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Before, &Asset->Tracks[0].Data, 0));
				Actor->Destroy();
			}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionRestoredTest, "Railway.Rendering.Constructions.Restored", TestFlags)
bool FRailwayConstructionRestoredTest::RunTest(const FString&)
{
	// The construction of the neighbour is missing at first. When it comes back, both sides of the joint must notice.
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	AddExpectedMessagePlain(TEXT("simple rails are shown"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessagePlain(TEXT("SYNTH_Later"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	auto Gravel = Ballast(1.5), Later = Ballast(1.5);
	const FString Path = TEXT("/Temp/SYNTH_Later_") + FGuid::NewGuid().ToString();
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	AddTrack(*Asset, TEXT("A"), 0, 100, Gravel.Visual);
	AddTrack(*Asset, TEXT("B"), 200, 100, nullptr).Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(Path + TEXT(".SYNTH_Later")));
	Connect(*Asset, TEXT("A"), EEnd::End, TEXT("B"), EEnd::End);
	auto *A = Show(*World, *Asset, TEXT("A")), *B = Show(*World, *Asset, TEXT("B"));
	TestTrue(TEXT("Missing: closed on this side and reported on the other"), EndFace(*A, 100) > 1 && B->GetProblem().Contains(TEXT("SYNTH_Later")));
	Later.Visual->Rename(TEXT("SYNTH_Later"), CreatePackage(*Path));
	Asset->MarkChanged();
	A->Update();
	B->Update();
	TestTrue(TEXT("Restored: ") + B->GetProblem(), B->GetProblem().IsEmpty());
	TestTrue(TEXT("The joint of equal beds is open on both sides"), EndFace(*A, 100) == 0 && EndFace(*B, 100) == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionUndoDeleteTest, "Railway.Rendering.Constructions.UndoDelete", TestFlags)
bool FRailwayConstructionUndoDeleteTest::RunTest(const FString&)
{
	// A deleted actor comes back as the same object. What it had drawn must not be taken for the present state.
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto Gravel = Ballast(1.5), Solid = Slab();
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Asset(NewObject<URailwayTrackGeometryDefinition>());
	auto& Track = AddTrack(*Asset, TEXT("A"), 0, 500, Gravel.Visual);
	AddChange(Track, 250, Solid.Visual);
	Asset->MarkChanged();
	auto* Actor = Show(*World, *Asset, TEXT("A"));
	Actor->SetFlags(RF_Transactional);
	const auto Before = Sleepers(*Actor);
	const int32 Count = Actor->Render->GetActiveChunkCount();
	TestTrue(TEXT("Shown"), Before.Num() > 100 && Count > 1);
	for (int32 Round = 0; Round < 2; ++Round)
	{
		GEditor->BeginTransaction(INVTEXT("Delete"));
		World->EditorDestroyActor(Actor, true);
		GEditor->EndTransaction();
		TestTrue(TEXT("Deleted"), !IsValid(Actor));
		if (!TestTrue(TEXT("Undo"), GEditor->UndoTransaction() && IsValid(Actor))) return false;
		Refresh(*Actor);
		TestTrue(TEXT("Shown again: ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty() && Actor->Render->GetActiveChunkCount() == Count);
		TestTrue(TEXT("The same sleepers, none twice"), Sleepers(*Actor) == Before);
	}
	GEditor->ResetTransaction(INVTEXT("Test"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionNeighbourTest, "Railway.Rendering.Constructions.Neighbours", TestFlags)
bool FRailwayConstructionNeighbourTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto Gravel = Ballast(1.5), Solid = Slab();
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	AddTrack(*Asset, TEXT("A"), 0, 500.1, Gravel.Visual);
	AddTrack(*Asset, TEXT("B"), 1000, 500.1, Gravel.Visual); // runs against A
	auto *A = Show(*World, *Asset, TEXT("A")), *B = Show(*World, *Asset, TEXT("B"));
	const double Area = (3 + 4.5) / 2 * .5, SlabArea = 2.8 * .3, X = 500.1;
	const auto Least = [&]
	{
		auto All = Sleepers(*A);
		All.Append(Sleepers(*B));
		All.Sort();
		double Result = UE_MAX_FLT;
		for (int32 I = 1; I < All.Num(); ++I) Result = FMath::Min(Result, All[I] - All[I - 1]);
		return Result;
	};
	TestEqual(TEXT("Without a connection both ends are free, first track"), EndFace(*A, X), Area, 1e-3);
	TestEqual(TEXT("Without a connection both ends are free, second track"), EndFace(*B, X), -Area, 1e-3);
	const auto Update = [&] { A->Update(); B->Update(); };

	Connect(*Asset, TEXT("A"), EEnd::End, TEXT("B"), EEnd::End);
	Update();
	TestTrue(FString::Printf(TEXT("Connecting builds only the ends: %d and %d chunks"), Rebuilt(*A), Rebuilt(*B)), Rebuilt(*A) == 1 && Rebuilt(*B) == 1);
	TestTrue(TEXT("The joint is open"), EndFace(*A, X) == 0 && EndFace(*B, X) == 0);
	TestTrue(FString::Printf(TEXT("Sleepers at the joint keep their distance: %.3f m"), Least()), Least() >= .324);

	Asset->FindTrack(TEXT("B"))->Visual = Solid.Visual;
	Asset->MarkChanged();
	Update();
	TestEqual(TEXT("Another construction of the neighbour closes this track"), EndFace(*A, X), Area, 1e-3);
	TestEqual(TEXT("and the neighbour"), EndFace(*B, X), -SlabArea, 1e-3);
	TestEqual(TEXT("with one new chunk"), Rebuilt(*A), 1);

	// An edit of the neighbour's definition reaches this track, which does not use it.
	Solid.Visual->SleeperSpacingMeters = .6;
	Edited(*Solid.Visual);
	Refresh(*A);
	Refresh(*B);
	TestTrue(FString::Printf(TEXT("Its new sleepers keep their distance, too: %.3f m"), Least()), Least() >= .299);
	TestEqual(TEXT("No rails for this"), Rebuilt(*A), 0);

	// The far end of the neighbour and any other track have no influence.
	const auto Generation = A->Render->GetGenerationId();
	auto& Far = *Asset->FindTrack(TEXT("B"));
	Far.Visual = Gravel.Visual;
	AddChange(Far, 100, Solid.Visual);
	AddTrack(*Asset, TEXT("C"), 2000, 2100, Gravel.Visual);
	Asset->MarkChanged();
	Update();
	TestEqual(TEXT("A change far away does not rebuild this track"), A->Render->GetGenerationId(), Generation);

	Asset->Connections.Reset();
	Asset->MarkChanged();
	Update();
	TestEqual(TEXT("Disconnected again"), EndFace(*A, X), Area, 1e-3);

	// Two short tracks between long ones.
	auto* Chain = NewObject<URailwayTrackGeometryDefinition>();
	const double Places[] = {0, 40.1, 40.4, 40.75, 80};
	const FName Names[] = {TEXT("K"), TEXT("L"), TEXT("M"), TEXT("N")};
	for (int32 I = 0; I < 4; ++I)
	{
		AddTrack(*Chain, Names[I], Places[I], Places[I + 1], I % 2 ? Solid.Visual : Gravel.Visual);
		if (I) Connect(*Chain, Names[I], EEnd::Start, Names[I - 1], EEnd::End);
	}
	TArray<double> All;
	for (const FName Name : Names)
	{
		auto* Actor = Show(*World, *Chain, Name);
		TestTrue(TEXT("Shown: ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty());
		All.Append(Sleepers(*Actor));
	}
	All.Sort();
	for (int32 I = 1; I < All.Num(); ++I)
		TestTrue(FString::Printf(TEXT("Short tracks: sleepers at %.3f and %.3f m"), All[I - 1], All[I]), All[I] - All[I - 1] >= .299 && All[I] - All[I - 1] <= .976);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionPreviewTest, "Railway.Rendering.Constructions.Preview", TestFlags)
bool FRailwayConstructionPreviewTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto Gravel = Ballast(1.5), Wide = Ballast(2), Solid = Slab();
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	auto& Track = AddTrack(*Asset, TEXT("A"), 0, 900, Gravel.Visual);
	AddChange(Track, 300, Wide.Visual, 50);
	AddChange(Track, 700, Solid.Visual);
	Asset->MarkChanged();
	auto* Actor = World->SpawnActor<ARailwayTrackActor>();
	Actor->Geometry = Asset;
	Actor->TrackId = TEXT("A");
	auto& Render = *Actor->Render;
	const auto Finish = [&]
	{
		const double Start = FPlatformTime::Seconds();
		while (Render.GetState() == ERailwayRenderState::Building && FPlatformTime::Seconds() - Start < 30)
		{
			Render.PumpStreaming(Render.StreamingViewLocation);
			FPlatformProcess::Sleep(.001f);
		}
		return Render.GetState() == ERailwayRenderState::Ready;
	};
	// In the background, as in the editor and in the game.
	Actor->Update();
	TestTrue(TEXT("Shown by jobs in the background"), Finish() && Chunks(*Actor).Num() == Render.GetChunks().Num());
	const int32 Count = Render.GetChunks().Num();

	// Around the change the width is between both forms.
	const auto Widest = [&](double X)
	{
		double Result = 0;
		for (const auto& Pair : Chunks(*Actor))
		{
			const auto& Points = Pair.Value->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
			for (uint32 I = 0; I < Points.GetNumVertices(); ++I)
			{
				const FVector P = Pair.Value->GetRelativeTransform().TransformPosition(FVector(Points.VertexPosition(I))) / 100;
				if (FMath::Abs(P.X - X) < 1e-3) Result = FMath::Max(Result, FMath::Abs(P.Y));
			}
		}
		return Result;
	};
	TestEqual(TEXT("Before the transition"), Widest(275), 2.25, 1e-3);
	TestEqual(TEXT("In its middle"), Widest(300), 2.5, 1e-3);
	TestEqual(TEXT("Behind the transition"), Widest(325), 2.75, 1e-3);

	// A temporary track that ends before the last change, then back.
	const auto Short = NewObject<URailwayTrackGeometryDefinition>();
	FString Error;
	const auto Temporary = URailwayTrackGeometryDefinition::BuildTrack(AddTrack(*Short, TEXT("T"), 0, 450, nullptr).Data, Error);
	FRailwayPreviewOptions Options;
	Options.MaxChunksPerFrame = 100;
	Render.SetPreviewOverride(Temporary, Options);
	TestTrue(TEXT("Temporary track is shown: ") + Render.GetLastError(), Finish() && Render.GetChunks().Last().S1.Value == 450);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); // the constructions behind the temporary end are still needed
	Render.CancelPreview();
	TestTrue(TEXT("The track is back: ") + Render.GetLastError(), Finish() && Render.GetChunks().Num() == Count);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionHighlightTest, "Railway.Rendering.Constructions.Highlight", TestFlags)
bool FRailwayConstructionHighlightTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto Gravel = Ballast(1.5), Solid = Slab();
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	AddChange(AddTrack(*Asset, TEXT("A"), 0, 900, Gravel.Visual), 300, Solid.Visual);
	Asset->MarkChanged();
	auto* Actor = Show(*World, *Asset, TEXT("A"));
	const auto Before = Chunks(*Actor);
	const auto Marked = [&]
	{
		TArray<double> Result;
		for (const auto& Pair : Chunks(*Actor))
			if (Pair.Value->GetOverlayMaterial()) Result.Add(Pair.Key);
		Result.Sort();
		return Result;
	};
	const FRailwayStationRange Range[] = {{290, 310}};
	Actor->Render->SetHighlightRanges(Range);
	const auto Now = Marked();
	TestTrue(TEXT("The chunks on both sides of a change are marked"), Now.Num() == 2 && Now[1] == 300);
	TestEqual(TEXT("Marking builds nothing"), Kept(Before, Chunks(*Actor)), Before.Num());
	Asset->FindTrack(TEXT("A"))->VisualChanges[0].StationMeters = 305;
	Asset->MarkChanged();
	Actor->Update();
	TestTrue(TEXT("The new chunks are marked"), Marked().Num() == 2 && Marked()[1] == 305);
	Actor->Render->SetHighlightRanges({});
	TestEqual(TEXT("No mark is left"), Marked().Num(), 0);
	return true;
}

/** A ring of two half circles: every end has a neighbour, and following them comes back to the start. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionRingTest, "Railway.Rendering.Constructions.Ring", TestFlags)
bool FRailwayConstructionRingTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto Gravel = Ballast(1.5);
	constexpr double Radius = 60;
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	const FName Names[] = {TEXT("A"), TEXT("B")};
	for (int32 I = 0; I < 2; ++I)
	{
		auto& Data = AddTrack(*Asset, Names[I], 0, UE_DOUBLE_PI * Radius, Gravel.Visual).Data;
		Data.StartPositionMeters = {0, I ? 2 * Radius : 0};
		Data.StartHeadingRadians = I ? UE_DOUBLE_PI : 0;
		Data.HorizontalElements[0].Type = ERailwayHorizontalElementType::Arc;
		Data.HorizontalElements[0].StartCurvaturePerMeter = Data.HorizontalElements[0].EndCurvaturePerMeter = 1 / Radius;
	}
	Connect(*Asset, Names[0], EEnd::End, Names[1], EEnd::Start);
	Connect(*Asset, Names[1], EEnd::End, Names[0], EEnd::Start);
	TArray<double> Angles;
	for (const FName Name : Names)
	{
		auto* Actor = Show(*World, *Asset, Name);
		TestTrue(TEXT("Shown: ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty());
		TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(Actor);
		for (auto* Part : Parts)
			for (int32 I = 0; I < (Part->ComponentHasTag(TEXT("RailwaySleeper")) ? Part->GetInstanceCount() : 0); ++I)
			{
				FTransform At;
				Part->GetInstanceTransform(I, At);
				const FVector P = (At * Part->GetRelativeTransform()).GetLocation() / 100;
				Angles.Add(FMath::Atan2(P.Y - Radius, P.X) + UE_DOUBLE_PI);
			}
	}
	Angles.Sort();
	double Least = UE_MAX_FLT, Most = 0;
	for (int32 I = 0; I < Angles.Num(); ++I)
	{
		const double Next = I + 1 < Angles.Num() ? Angles[I + 1] : Angles[0] + 2 * UE_DOUBLE_PI;
		Least = FMath::Min(Least, (Next - Angles[I]) * Radius);
		Most = FMath::Max(Most, (Next - Angles[I]) * Radius);
	}
	TestTrue(FString::Printf(TEXT("%d sleepers, distance %.3f to %.3f m"), Angles.Num(), Least, Most), Angles.Num() > 400 && Least >= .324 && Most <= .976);
	return true;
}
#endif
