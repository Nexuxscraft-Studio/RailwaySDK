#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "RailwayVisualFixtures.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "StaticMeshResources.h"
#include "Tests/AutomationEditorCommon.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"

namespace RailwayTrackJointTests
{
constexpr auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
using EEnd = ERailwayTrackEnd;

/** Straight track on the X axis from Start to End in metres; it may run backwards. */
FRailwayStoredTrack& AddTrack(URailwayTrackGeometryDefinition& Asset, FName Id, double Start, double End, URailwayTrackVisualDefinition* Visual)
{
	auto& Track = Asset.Tracks.AddDefaulted_GetRef();
	auto& D = Track.Data;
	D.SegmentId = Id;
	D.GaugeMeters = 1;
	D.GaugeMeasurementDepthMeters = .014;
	D.CantReferenceWidthMeters = 1.05;
	D.StartPositionMeters = {Start, 0};
	D.StartHeadingRadians = End < Start ? UE_DOUBLE_PI : 0;
	const double Length = FMath::Abs(End - Start);
	auto& E = D.HorizontalElements.AddDefaulted_GetRef();
	E.ElementId = FGuid::NewGuid();
	E.LengthMeters = Length;
	D.ProfilePoints.SetNum(2);
	D.ProfilePoints[1].StationMeters = Length;
	D.CantPoints.SetNum(2);
	D.CantPoints[1].StationMeters = Length;
	Track.Visual = Visual;
	Asset.MarkChanged();
	return Track;
}

void Connect(URailwayTrackGeometryDefinition& Asset, FName A, EEnd EndA, FName B, EEnd EndB)
{
	auto& C = Asset.Connections.AddDefaulted_GetRef();
	C.ConnectionId = FGuid::NewGuid();
	C.TrackA = A;
	C.EndA = EndA;
	C.TrackB = B;
	C.EndB = EndB;
	Asset.MarkChanged();
}

ARailwayTrackActor* Show(UWorld& World, URailwayTrackGeometryDefinition& Asset, FName Id)
{
	auto* Actor = World.SpawnActor<ARailwayTrackActor>();
	Actor->Geometry = &Asset;
	Actor->TrackId = Id;
	Actor->Render->bAsyncGeneration = false;
	Actor->Render->bStreaming = false;
	Actor->Update();
	return Actor;
}

/** Places of the sleepers along the X axis in metres. */
TArray<double> Sleepers(const ARailwayTrackActor& Actor)
{
	TArray<double> Result;
	TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(&Actor);
	for (auto* Part : Parts)
		for (int32 I = 0; I < (Part->ComponentHasTag(TEXT("RailwaySleeper")) ? Part->GetInstanceCount() : 0); ++I)
		{
			FTransform At;
			Part->GetInstanceTransform(I, At);
			Result.Add((At * Part->GetRelativeTransform()).GetLocation().X / 100);
		}
	Result.Sort();
	return Result;
}

/** Area of the faces of the trackbed across the track at X in square metres; positive: they look towards +X. */
double EndFace(const ARailwayTrackActor& Actor, double X, int32 FirstBedSlot = 2)
{
	double Area = 0;
	TInlineComponentArray<UStaticMeshComponent*> Parts(&Actor);
	for (auto* Part : Parts)
	{
		if (Part->IsA<UInstancedStaticMeshComponent>() || !Part->GetStaticMesh()) continue;
		const auto& Lod = Part->GetStaticMesh()->GetRenderData()->LODResources[0];
		for (const auto& Section : Lod.Sections)
			for (uint32 T = 0; T < (Section.MaterialIndex >= FirstBedSlot ? Section.NumTriangles : 0); ++T)
			{
				FVector P[3];
				for (int32 J = 0; J < 3; ++J)
					P[J] = (Part->GetRelativeTransform().TransformPosition(FVector(Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(Lod.IndexBuffer.GetIndex(Section.FirstIndex + 3 * T + J))))) / 100;
				if (FMath::Abs(P[0].X - X) > 1e-3 || FMath::Abs(P[1].X - X) > 1e-3 || FMath::Abs(P[2].X - X) > 1e-3) continue;
				Area += FVector::CrossProduct(P[2] - P[0], P[1] - P[0]).X / 2;
			}
	}
	return Area;
}
}

using namespace RailwayTrackJointTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayJointSleeperTest, "Railway.Rendering.Joints.Sleepers", TestFlags)
bool FRailwayJointSleeperTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* Visual = RailwayVisualTests::MakeVisual();
	const double Spacing = Visual->SleeperSpacingMeters;
	for (const double Length : {19.5, 19.6, 20.1, 20.14}) // the first one is a multiple of the spacing
		for (const auto EndA : {EEnd::End, EEnd::Start})
			for (const auto EndB : {EEnd::Start, EEnd::End})
			{
				auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
				AddTrack(*Asset, TEXT("A"), EndA == EEnd::End ? 0 : Length, EndA == EEnd::End ? Length : 0, Visual);
				AddTrack(*Asset, TEXT("B"), EndB == EEnd::Start ? Length : Length + 20.1, EndB == EEnd::Start ? Length + 20.1 : Length, Visual);
				Connect(*Asset, TEXT("A"), EndA, TEXT("B"), EndB);
				auto *A = Show(*World, *Asset, TEXT("A")), *B = Show(*World, *Asset, TEXT("B"));
				const FString Name = FString::Printf(TEXT("%.2f m, %s of A to %s of B"), Length, EndA == EEnd::End ? TEXT("end") : TEXT("start"), EndB == EEnd::End ? TEXT("end") : TEXT("start"));
				auto All = Sleepers(*A);
				TestTrue(Name + TEXT(": both tracks are shown ") + A->GetProblem() + B->GetProblem(), All.Num() > 25 && Sleepers(*B).Num() > 25);
				All.Append(Sleepers(*B));
				All.Sort();
				double Least = UE_MAX_FLT, Most = 0;
				for (int32 I = 1; I < All.Num(); ++I)
				{
					Least = FMath::Min(Least, All[I] - All[I - 1]);
					Most = FMath::Max(Most, All[I] - All[I - 1]);
				}
				TestTrue(FString::Printf(TEXT("%s: smallest distance of sleepers %.3f m, half a spacing is %.3f m"), *Name, Least, Spacing / 2), Least >= Spacing / 2 - 1e-4);
				TestTrue(FString::Printf(TEXT("%s: largest distance of sleepers %.3f m, one and a half spacings are %.3f m"), *Name, Most, Spacing * 1.5), Most <= Spacing * 1.5 + 1e-4);
				A->Destroy();
				B->Destroy();
			}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayJointBedTest, "Railway.Rendering.Joints.TrackbedEnds", TestFlags)
bool FRailwayJointBedTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto *First = RailwayVisualTests::MakeVisual(), *Second = RailwayVisualTests::MakeVisual();
	for (auto& P : Second->Trackbed->TopSurface) P.PositionMeters.X *= 1.25;
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	AddTrack(*Asset, TEXT("A"), 0, 20, First);
	AddTrack(*Asset, TEXT("B"), 20, 40, First);
	AddTrack(*Asset, TEXT("C"), 40, 60, Second);
	Connect(*Asset, TEXT("A"), EEnd::End, TEXT("B"), EEnd::Start);
	Connect(*Asset, TEXT("B"), EEnd::End, TEXT("C"), EEnd::Start);
	auto *A = Show(*World, *Asset, TEXT("A")), *B = Show(*World, *Asset, TEXT("B")), *C = Show(*World, *Asset, TEXT("C"));
	// Trapezium between the surface and the line through its lowest points.
	const auto& P = First->Trackbed->TopSurface;
	const auto Area = [](const TArray<FRailwayTrackbedVertex>& Points)
	{
		double Sum = 0;
		for (int32 I = 1; I < Points.Num(); ++I)
			Sum += (Points[I].PositionMeters.X - Points[I - 1].PositionMeters.X) * ((Points[I].PositionMeters.Y + Points[I - 1].PositionMeters.Y) / 2 - Points[0].PositionMeters.Y);
		return Sum;
	};
	const double Small = Area(P), Large = Area(Second->Trackbed->TopSurface);
	TestEqual(TEXT("Closed at the free start"), EndFace(*A, 0), -Small, 1e-3);
	TestEqual(TEXT("Closed at the free end"), EndFace(*C, 60), Large, 1e-3);
	TestEqual(TEXT("Nothing between equal beds, first track"), EndFace(*A, 20), 0., 1e-9);
	TestEqual(TEXT("Nothing between equal beds, second track"), EndFace(*B, 20), 0., 1e-9);
	TestEqual(TEXT("Closed before another bed"), EndFace(*B, 40), Small, 1e-3);
	TestEqual(TEXT("Closed behind another bed"), EndFace(*C, 40), -Large, 1e-3);
	return true;
}
#endif
