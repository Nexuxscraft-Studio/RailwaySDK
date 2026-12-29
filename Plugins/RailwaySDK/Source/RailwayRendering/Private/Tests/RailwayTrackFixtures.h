#pragma once
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "RailwayVisualFixtures.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "StaticMeshResources.h"
#include "Tests/AutomationEditorCommon.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"

namespace RailwayTrackFixtures
{
constexpr auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
using EEnd = ERailwayTrackEnd;

/** Straight track on the X axis from Start to End in metres; it may run backwards. */
inline FRailwayStoredTrack& AddTrack(URailwayTrackGeometryDefinition& Asset, FName Id, double Start, double End, URailwayTrackVisualDefinition* Visual)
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

inline void Connect(URailwayTrackGeometryDefinition& Asset, FName A, EEnd EndA, FName B, EEnd EndB)
{
	auto& C = Asset.Connections.AddDefaulted_GetRef();
	C.ConnectionId = FGuid::NewGuid();
	C.TrackA = A;
	C.EndA = EndA;
	C.TrackB = B;
	C.EndB = EndB;
	Asset.MarkChanged();
}

inline ARailwayTrackActor* Show(UWorld& World, URailwayTrackGeometryDefinition& Asset, FName Id)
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
inline TArray<double> Sleepers(const ARailwayTrackActor& Actor)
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
inline double EndFace(const ARailwayTrackActor& Actor, double X, int32 FirstBedSlot = 2)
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
#endif
