#include "RenderUnreal/RailwayRenderMeshBuilder.h"
#include "RenderUnreal/RailwayStreamingStats.h"
#include "RenderGeometry/MeshBuffers.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace Railway::Rendering::Unreal
{
static FName SlotName(int32 Index)
{
	return FName(*FString::Printf(TEXT("RailwaySlot_%d"), Index));
}

bool ToMeshDescription(const FRenderMeshBuffers& In, FMeshDescription& Out, TArray<FText>& OutErrors)
{
	SCOPE_CYCLE_COUNTER(STAT_RRMeshDescription);
	const auto Reject = [&](const TCHAR* Message)
	{
		OutErrors.Add(FText::FromString(Message));
		return false;
	};
	const size_t N = In.VertexCount();
	if (!N || N > MAX_int32 || In.Positions.size() != 3*N || In.Normals.size() != 3*N ||
		In.Tangents.size() != 3*N || In.BinormalSigns.size() != N || In.UV0.size() != 2*N ||
		In.UV1.size() != 2*N || In.LocalDistance.size() != N ||
		(!In.UV3.empty() && In.UV3.size() != 2*N) || (!In.Colors.empty() && In.Colors.size() != 4*N) || In.Indices.empty() || In.Indices.size() > MAX_int32)
	{
		return Reject(TEXT("Incomplete rail vertex or index buffers."));
	}

	FMeshDescription Mesh;
	FStaticMeshAttributes Attributes(Mesh);
	Attributes.Register();
	auto Positions = Attributes.GetVertexPositions();
	auto Normals = Attributes.GetVertexInstanceNormals();
	auto Tangents = Attributes.GetVertexInstanceTangents();
	auto Signs = Attributes.GetVertexInstanceBinormalSigns();
	auto UVs = Attributes.GetVertexInstanceUVs();
	UVs.SetNumChannels(In.UV3.empty() ? 3 : 4);
	auto Colors = Attributes.GetVertexInstanceColors();
	Mesh.ReserveNewVertices(int32(N));
	Mesh.ReserveNewVertexInstances(int32(N));
	Mesh.ReserveNewTriangles(int32(In.Indices.size()/3));

	for (size_t I = 0; I < N; ++I)
	{
		const auto Read = [I](const std::vector<float>& Data)
		{
			return FVector3f(Data[3*I], Data[3*I+1], Data[3*I+2]);
		};
		const FVertexID Vertex = Mesh.CreateVertex();
		const FVertexInstanceID Instance = Mesh.CreateVertexInstance(Vertex);
		Positions[Vertex] = Read(In.Positions);
		Normals[Instance] = Read(In.Normals);
		Tangents[Instance] = Read(In.Tangents);
		Signs[Instance] = In.BinormalSigns[I];
		UVs.Set(Instance, 0, FVector2f(In.UV0[2*I], In.UV0[2*I+1]));
		UVs.Set(Instance, 1, FVector2f(In.UV1[2*I], In.UV1[2*I+1]));
		UVs.Set(Instance, 2, FVector2f(In.LocalDistance[I], 0));
		if (!In.UV3.empty())
		{

			UVs.Set(Instance, 3, FVector2f(In.UV3[2*I], In.UV3[2*I+1]));
			if (UVs.Get(Instance, 3).ContainsNaN()) return Reject(TEXT("Invalid imported UV."));
		}
		if (!In.Colors.empty())
		{
			const auto* C = In.Colors.data() + 4*I;
			Colors[Instance] = FVector4f(C[0], C[1], C[2], C[3]) / 255.f;
		}
		if (Positions[Vertex].ContainsNaN() || !Normals[Instance].IsNormalized() ||
			!Tangents[Instance].IsNormalized() || FMath::Abs(Signs[Instance]) != 1 ||
			UVs.Get(Instance, 0).ContainsNaN() || UVs.Get(Instance, 1).ContainsNaN())
		{
			return Reject(TEXT("Invalid rail vertex attributes."));
		}
	}

	size_t Next = 0;
	for (const FMeshSection& Section : In.Sections)
	{
		if (Section.FirstIndex != Next || !Section.IndexCount || Section.IndexCount % 3 ||
			Next + Section.IndexCount > In.Indices.size())
		{
			return Reject(TEXT("Invalid rail mesh section."));
		}
		const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = SlotName(Section.MaterialSlot);
		const size_t End = Next + Section.IndexCount;
		for (; Next < End; Next += 3)
		{
			FVertexInstanceID Triangle[3];
			FVector3f P[3];
			for (int32 J = 0; J < 3; ++J)
			{
				const uint32 Index = In.Indices[Next+J];
				if (Index >= N) return Reject(TEXT("Rail mesh index out of bounds."));
				// One instance per vertex in a fresh description, sequential IDs.
				Triangle[J] = FVertexInstanceID(Index);
				P[J] = Positions[FVertexID(Index)];
			}
			if (((P[1]-P[0]) ^ (P[2]-P[0])).IsZero()) return Reject(TEXT("Collapsed rail triangle."));
			Mesh.CreateTriangle(Group, Triangle);
		}
	}
	if (Next != In.Indices.size()) return Reject(TEXT("Unassigned rail triangles."));
	Out = MoveTemp(Mesh);
	return true;
}

UStaticMesh* BuildTransientStaticMesh(UObject* Outer, TConstArrayView<const FMeshDescription*> Lods,
	TConstArrayView<UMaterialInterface*> Materials, const FRailwayPreviewSampling&, TArray<FText>& OutErrors)
{
	SCOPE_CYCLE_COUNTER(STAT_RRStaticMesh);
	check(IsInGameThread());
	if (!Outer || Lods.IsEmpty() || Lods.Num() > MAX_STATIC_MESH_LODS ||
		Lods.ContainsByPredicate([](const FMeshDescription* D) { return !D || !D->Triangles().Num(); }) || Materials.IsEmpty() || Materials.Contains(nullptr))
	{
		OutErrors.Add(FText::FromString(TEXT("Preview rails require populated LODs and valid materials.")));
		return nullptr;
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient | RF_DuplicateTransient | RF_TextExportTransient);
	for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
		Mesh->GetStaticMaterials().Emplace(Materials[Slot], SlotName(Slot));
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;
	Params.bMarkPackageDirty = false;
	Params.bCommitMeshDescription = false;
	Params.bBuildSimpleCollision = false;
	Params.bAllowCpuAccess = false;
	Params.PerLODOverrides.SetNum(Lods.Num());
	for (auto& Override : Params.PerLODOverrides) Override.bUseFullPrecisionUVs = true;
	TArray<const FMeshDescription*> Descriptions;
	Descriptions.Append(Lods.GetData(), Lods.Num());
	if (!Mesh->BuildFromMeshDescriptions(Descriptions, Params) || !(Mesh->GetBounds().SphereRadius > 0) ||
		Mesh->GetBounds().ContainsNaN())
	{
		OutErrors.Add(FText::FromString(TEXT("Static mesh build failed or returned invalid rail bounds.")));
		return nullptr;
	}
	// The fast builder enables triangle collision on its sections. Only the empty simple shape is usable.
	Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	return Mesh;
}
}
