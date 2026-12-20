#if WITH_DEV_AUTOMATION_TESTS
#include "RailMeshConversion.h"
#include "RailwayVisualDefinitions.h"
#include "Engine/StaticMesh.h"
#include "Editor.h"
#include "StaticMeshAttributes.h"
#include "Misc/AutomationTest.h"
#include "RenderGeometry/RailProfile.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayMeshConversionTest, "Railway.Rendering.Editor.SyntheticRailMeshConversion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayMeshConversionTest::RunTest(const FString&)
{
	using Lib=URailwayRailMeshConversionLibrary;
	for (bool Box : {true,false})
	{
		auto* Source=NewObject<UStaticMesh>(GetTransientPackage(),NAME_None,RF_Transient);
		Source->bAllowCPUAccess=false;
		Source->GetNaniteSettings().bEnabled=!Box;
		Source->AddSourceModel();
		FMeshDescription MD;
		FStaticMeshAttributes A(MD);
		A.Register();
		auto UV=A.GetVertexInstanceUVs();
		UV.SetNumChannels(3);
		TArray<FPolygonGroupID> Groups;
		for (auto Slot : {FName("SYNTH_Base"),FName("SYNTH_Head")})
		{
			Source->GetStaticMaterials().Emplace(nullptr,Slot,Slot);
			Groups.Add(MD.CreatePolygonGroup());
			A.GetPolygonGroupMaterialSlotNames()[Groups.Last()]=Slot;
		}
		TArray<FVector2f> Loop;
		if (Box) Loop={{-2.5f,-10},{2.5f,-10},{2.5f,0},{-2.5f,0}};
		else
		{
			const auto Synthetic=Railway::Rendering::SyntheticRailA();
			for (auto P : Synthetic.Lods.front()) Loop.Emplace(float(P.U*100),float(P.V*100));
		}
		for (int32 I=0; I<Loop.Num(); ++I)
		{
			auto Delta=Loop[(I+1)%Loop.Num()]-Loop[I];
			auto N=FVector3f(0,Delta.Y,-Delta.X).GetSafeNormal();
			TArray<FVertexInstanceID> Id;
			for (int32 K=0; K<4; ++K)
			{
				auto P=Loop[(I+K%2)%Loop.Num()];
				auto V=MD.CreateVertex();
				A.GetVertexPositions()[V]=FVector3f(float(K/2)*200,P.X,P.Y+5);
				auto W=MD.CreateVertexInstance(V);
				Id.Add(W);
				A.GetVertexInstanceNormals()[W]=N;
				A.GetVertexInstanceTangents()[W]={1,0,0};
				A.GetVertexInstanceBinormalSigns()[W]=-1;
				UV.Set(W,0,{float(K/2),float(K%2)});
				UV.Set(W,1,{0,float(K%2)});
				UV.Set(W,2,{1,float(K%2)});
			}
			TArray<FVertexInstanceID> First={Id[0],Id[2],Id[1]}, Second={Id[1],Id[2],Id[3]};
			MD.CreateTriangle(Groups[I%2],First);
			MD.CreateTriangle(Groups[I%2],Second);
		}
		Source->CreateMeshDescription(0,MoveTemp(MD));
		Source->CommitMeshDescription(0);
		auto* D=NewObject<URailwayRailMeshDefinition>(GetTransientPackage(),NAME_None,RF_Transient|RF_Transactional);
		D->SourceMesh=Source;
		if (!TestTrue(TEXT("Detect crown"),Lib::DetectReferencePoint(*D))) return false;
		TestTrue(TEXT("Height in metres"),FMath::Abs(D->ReferencePointMeters.Y-.05)<1e-6);
		if (!TestTrue(TEXT("Convert synthetic prism"),Lib::ConvertRailMesh(*D))) return false;
		TestTrue(TEXT("Fresh"),Lib::GetConversionState(*D,true)==ERailwayConversionState::UpToDate);
		const auto PayloadHash=D->CompiledDataHash;
		if (!TestTrue(TEXT("Undo conversion"),GEditor->UndoTransaction() && D->Compiled.Lods.IsEmpty())) return false;
		if (!TestTrue(TEXT("Redo conversion"),GEditor->RedoTransaction() && !D->Compiled.Lods.IsEmpty() &&
			D->CompiledDataHash==PayloadHash)) return false;
		D->AdditionalSourceLods.AddDefaulted();
		if (!TestTrue(TEXT("Supplied LOD conversion"),Lib::ConvertRailMesh(*D) && D->Compiled.Lods.Num()==2 &&
			Lib::GetConversionState(*D,true)==ERailwayConversionState::UpToDate)) return false;
		D->AdditionalSourceLods[0].SourceLodIndex=97;
		TestTrue(TEXT("Missing LOD is stale"),Lib::GetConversionState(*D)==ERailwayConversionState::OutOfDate);
		D->AdditionalSourceLods.Reset();
		if (!Lib::ConvertRailMesh(*D)) return false;
		const auto Original=D->Compiled.Lods[0];
		TestEqual(TEXT("Wedges"),Original.Positions.Num(),4*Loop.Num());
		TestEqual(TEXT("Slots"),Original.Sections.Num(),2);
		TestEqual(TEXT("Source UV channels"),Original.UV2.Num(),Original.Positions.Num());
		D->LateralFieldAxis=ERailwaySignedAxis::NegY;
		TestTrue(TEXT("Stale after axis edit"),Lib::GetConversionState(*D)==ERailwayConversionState::OutOfDate);
		if (!TestTrue(TEXT("Mirrored source"),Lib::ConvertRailMesh(*D))) return false;
		const auto& Mirrored=D->Compiled.Lods[0];
		for (int32 I=0; I<Original.Indices.Num(); ++I)
		{
			int32 J=I%3==0?I:(I%3==1?I+1:I-1);
			auto P=Original.Positions[Original.Indices[I]];
			P.Y=-P.Y;
			TestTrue(TEXT("Winding and position"),P.Equals(Mirrored.Positions[Mirrored.Indices[J]],1.e-6f));
			TestEqual(TEXT("Mirror sign"),Mirrored.TangentsAndSigns[Mirrored.Indices[J]].W,1.f);
		}
		const auto Hash=D->CompiledDataHash;
		D->SourceLodIndex=97;
		TestFalse(TEXT("Reject unavailable LOD"),Lib::ConvertRailMesh(*D));
		TestEqual(TEXT("Preserve compiled hash"),D->CompiledDataHash,Hash);
	}
	return true;
}
#endif
