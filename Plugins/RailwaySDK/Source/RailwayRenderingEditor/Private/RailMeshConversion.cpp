#include "RailMeshConversion.h"
#include "RailwayVisualDefinitions.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSourceData.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace RailwayMeshEditor
{
using FDef = URailwayRailMeshDefinition;
using FData = FRailwayCompiledRailMesh;

FString SourceRevision(const FDef& D, const UStaticMesh& M, int32 Index)
{
	if (!M.GetSourceModels().IsValidIndex(Index)) return {};
	const auto* Bulk=M.GetSourceModel(Index).GetMeshDescriptionBulkData();
	FString Key=D.SourceMesh.ToString() + TEXT("|") + (Bulk ? Bulk->GetUnversionedIdString() : TEXT("missing"));
	for (auto Axis : {D.LongitudinalAxis,D.LateralFieldAxis,D.VerticalAxis})
		Key+=FString::Printf(TEXT("|%d"),int32(Axis));
	for (double N : {double(Index),D.UniformScale,D.SourceUnitsToMeters,D.ReferencePointMeters.X,
		D.ReferencePointMeters.Y,D.DetectReferenceDepthMeters,double(D.bOverrideSegmentStart),D.SegmentStartMeters,
		double(D.bOverrideSegmentLength),D.SegmentLengthMeters,D.SeamToleranceMeters,D.SeamNormalToleranceRadians})
		Key+=FString::Printf(TEXT("|%.17g"),N);
	for (const auto& Slot : M.GetStaticMaterials())
		Key+=TEXT("|")+Slot.MaterialSlotName.ToString()+TEXT("|")+GetPathNameSafe(Slot.MaterialInterface);
	return FMD5::HashAnsiString(*Key);
}

FString Revision(const FDef& D, const UStaticMesh& M)
{
	FString Key=SourceRevision(D,M,D.SourceLodIndex);
	for (const auto& Lod : D.AdditionalSourceLods)
	{
		auto* Source=Lod.SourceMesh.IsNull() ? &M : Lod.SourceMesh.LoadSynchronous();
		if (!Source || !Source->GetSourceModels().IsValidIndex(Lod.SourceLodIndex)) return {};
		Key+=TEXT("|")+Source->GetPathName()+TEXT("|")+SourceRevision(D,*Source,Lod.SourceLodIndex);
	}
	return D.AdditionalSourceLods.IsEmpty() ? Key : FMD5::HashAnsiString(*Key);
}

FString ContentHash(FData& Data)
{
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Ar(Writer,false);
	Data.Serialize(Ar);
	FMD5 Digest;
	Digest.Update(Bytes.GetData(),Bytes.Num());
	uint8 Result[16];
	Digest.Final(Result);
	return BytesToHex(Result,16);
}

// Intersect the reference section twice: head width at measurement depth, then crown at midpoint.
bool Crown(const FRailwayRailMeshLod& L, double X, double Depth, FVector2D& Out,
	const FVector2D& Reference, bool& OnSurface, double& Width)
{
	TArray<TPair<FVector2D,FVector2D>> Lines;
	double Top=-DBL_MAX;
	for (int32 I=0; I<L.Indices.Num(); I+=3)
	{
		FVector2D Ends[2];
		int32 N=0;
		for (int32 E=0; E<3; ++E)
		{
			FVector A(L.Positions[L.Indices[I+E]]), B(L.Positions[L.Indices[I+(E+1)%3]]);
			if ((A.X>X)==(B.X>X)) continue;
			auto P=A+(B-A)*((X-A.X)/(B.X-A.X));
			Ends[N++]={P.Y,P.Z};
			Top=FMath::Max(Top,P.Z);
		}
		if (N==2) Lines.Emplace(Ends[0],Ends[1]);
	}
	double Nearest=DBL_MAX;
	for (const auto& Pair : Lines)
	{
		auto Edge=Pair.Value-Pair.Key;
		double Norm=Edge.SizeSquared();
		double T=Norm>0?FMath::Clamp(FVector2D::DotProduct(Reference-Pair.Key,Edge)/Norm,0.,1.):0.;
		Nearest=FMath::Min(Nearest,(Pair.Key+Edge*T-Reference).Size());
	}
	OnSurface=Nearest<=1e-4 && Top-Reference.Y<=.002;
	auto Range=[&](int32 Axis,double Distance,double& Min,double& Max){
		Min=DBL_MAX; Max=-DBL_MAX;
		for (const auto& Pair : Lines)
		{
			auto A=Pair.Key, B=Pair.Value;
			if ((A[Axis]>Distance)==(B[Axis]>Distance)) continue;
			double V=(A+(B-A)*((Distance-A[Axis])/(B[Axis]-A[Axis])))[1-Axis];
			Min=FMath::Min(Min,V); Max=FMath::Max(Max,V);
		}
		return Min<Max;
	};
	double Low,High;
	if (!Range(1,Top-Depth,Low,High)) return false;
	Width=High-Low;
	Out.X=(Low+High)*.5;
	return Range(0,Out.X,Low,Out.Y);
}

bool ReadLevel(const FDef& D, UStaticMesh& M, FData& Data, FVector2D& Detected, TArray<FString>& Log, bool Detect, int32 Index, double& Width)
{
	auto Fail=[&](const TCHAR* Why){ Log.Add(FString(TEXT("Error: "))+Why); return false; };
	const double Scale=D.SourceUnitsToMeters*D.UniformScale;
	const double Tol=D.SeamToleranceMeters;
	if (!(Scale>0 && FMath::IsFinite(Scale) && Tol>0 && Tol<.025 && D.DetectReferenceDepthMeters>0 &&
		D.GaugeReferenceSliceFraction>0 && D.GaugeReferenceSliceFraction<1 && D.SeamNormalToleranceRadians>0 && FMath::IsFinite(D.SeamNormalToleranceRadians) && !D.ReferencePointMeters.ContainsNaN()))
		return Fail(TEXT("InvalidSettings: check scale, reference slice, depth and tolerance."));
	const int32 Axis[]={int32(D.LongitudinalAxis),int32(D.LateralFieldAxis),int32(D.VerticalAxis)};
	auto Transform=[&](FVector3f V){
		FVector3f R;
		for (int32 I=0; I<3; ++I) R[I]=V[Axis[I]/2]*(Axis[I]%2?-1.f:1.f);
		return R;
	};
	for (int32 I=0; I<3; ++I)
		if (Axis[I]>=6 || Axis[I]/2==Axis[(I+1)%3]/2) return Fail(TEXT("InvalidAxes: choose three distinct axes."));
	const bool Mirror=FVector3f::DotProduct(FVector3f::CrossProduct(Transform({1,0,0}),Transform({0,1,0})),Transform({0,0,1}))<0;
	FMeshDescription MD;
	if (!M.GetSourceModels().IsValidIndex(Index) || !M.CloneMeshDescription(Index,MD) || !MD.Triangles().Num())
		return Fail(TEXT("SourceMeshUnavailable: import the selected LOD or use LOD0."));
	FStaticMeshAttributes Attr(MD);
	auto Positions=Attr.GetVertexPositions();
	auto Normals=Attr.GetVertexInstanceNormals();
	auto Tangents=Attr.GetVertexInstanceTangents();
	auto Signs=Attr.GetVertexInstanceBinormalSigns();
	auto UV=Attr.GetVertexInstanceUVs();
	auto Colors=Attr.GetVertexInstanceColors();
	if (UV.GetNumChannels()<1) return Fail(TEXT("MissingUV: import UV0 along the rail."));
	if (UV.GetNumChannels()>3) Log.Add(TEXT("ExtraChannelsDropped: keeping UV0 to UV2."));
	if (M.IsHiResMeshDescriptionValid()) Log.Add(TEXT("HiResSourceIgnored"));
	if (MD.VertexInstances().Num()>65536) return Fail(TEXT("SourceMeshTooDense: simplify to 65536 wedges or fewer."));
	bool NeedN=false, NeedT=false;
	for (auto Id : MD.VertexInstances().GetElementIDs())
	{
		NeedN|=Normals[Id].IsNearlyZero();
		NeedT|=Tangents[Id].IsNearlyZero() || Signs[Id]==0;
	}
	if (NeedT || NeedN)
	{
		FStaticMeshOperations::ComputeTriangleTangentsAndNormals(MD);
		FStaticMeshOperations::ComputeTangentsAndNormals(MD,EComputeNTBsFlags::UseMikkTSpace|EComputeNTBsFlags::Tangents|
			(NeedN ? EComputeNTBsFlags::Normals : EComputeNTBsFlags::None));
		Log.Add(TEXT("TangentsComputed on source clone."));
	}
	for (const auto& Slot : M.GetStaticMaterials())
	{
		if (Slot.MaterialSlotName.IsNone() || Data.MaterialSlotNames.Contains(Slot.MaterialSlotName))
			return Fail(TEXT("InvalidMaterial: give each material slot a unique name."));
		Data.MaterialSlotNames.Add(Slot.MaterialSlotName);
		Data.MaterialSlotDefaults.Emplace(Slot.MaterialInterface.Get());
	}
	auto& L=Data.Lods.AddDefaulted_GetRef();
	TMap<FVertexInstanceID,int32> Map;
	TArray<int32> SlotIds;
	double Min=DBL_MAX, Max=-DBL_MAX;
	auto Names=Attr.GetPolygonGroupMaterialSlotNames();
	for (auto Group : MD.PolygonGroups().GetElementIDs())
	{
		int32 Slot=M.GetMaterialIndex(Names[Group]);
		if (Slot==INDEX_NONE)
			Slot=M.GetStaticMaterials().IndexOfByPredicate([&](const auto& S){return S.ImportedMaterialSlotName==Names[Group];});
		if (Slot==INDEX_NONE && Data.MaterialSlotNames.Num()==1) Slot=0;
		if (Slot==INDEX_NONE) return Fail(TEXT("InvalidMaterial: unknown source polygon group."));
		FRailwayRailMeshSection Section{uint32(L.Indices.Num()),0,uint32(Slot)};
		for (auto Triangle : MD.GetPolygonGroupTriangles(Group))
		{
			auto Wedges=MD.GetTriangleVertexInstances(Triangle);
			for (int32 K : {0,Mirror?2:1,Mirror?1:2})
			{
				auto W=Wedges[K];
				if (!Map.Contains(W))
				{
					auto P=Transform(Positions[MD.GetVertexInstanceVertex(W)])*float(Scale);
					auto N=Transform(Normals[W]).GetSafeNormal(), T=Transform(Tangents[W]).GetSafeNormal();
					if (P.ContainsNaN() || N.ContainsNaN() || T.ContainsNaN() || N.IsNearlyZero() || T.IsNearlyZero() ||
						!FMath::IsFinite(Signs[W]) || Signs[W]==0) return Fail(TEXT("NonFinite or invalid tangent basis."));
					Min=FMath::Min(Min,double(P.X)); Max=FMath::Max(Max,double(P.X));
					Map.Add(W,L.Positions.Add(P));
					L.Normals.Add(N); L.TangentsAndSigns.Emplace(T,(Mirror?-1.f:1.f)*FMath::Sign(Signs[W]));
					L.Colors.Add(FLinearColor(Colors[W]).ToFColor(false));
					SlotIds.Add(Slot);
					for (int32 Channel=0; Channel<3 && Channel<UV.GetNumChannels(); ++Channel)
					{
						auto Value=UV.Get(W,Channel);
						if (Value.ContainsNaN()) return Fail(TEXT("NonFinite: check UV coordinates."));
						(Channel==0?L.UV0:Channel==1?L.UV1:L.UV2).Add(Value);
					}
				}
				L.Indices.Add(Map[W]);
			}
		}
		Section.IndexCount=uint32(L.Indices.Num())-Section.FirstIndex;
		if (Section.IndexCount) L.Sections.Add(Section);
	}
	const double Start=D.bOverrideSegmentStart?D.SegmentStartMeters:Min;
	Data.SegmentLength=float(D.bOverrideSegmentLength?D.SegmentLengthMeters:Max-Start);
	if (!(Data.SegmentLength>=.05 && Data.SegmentLength<=50)) return Fail(TEXT("SegmentLengthInvalid: expected 0.05 to 50 metres."));
	if (!(FMath::Abs(Start-Min)<=Tol && FMath::Abs(Start+Data.SegmentLength-Max)<=Tol))
		return Fail(TEXT("SegmentLengthMismatch: check start and length overrides."));
	if (L.Positions.Num()>20000*Data.SegmentLength) return Fail(TEXT("SourceMeshTooDense: maximum 20000 wedges per metre."));
	bool OnSurface=false;
	Width=0;
	if (!Crown(L,FMath::Clamp(Start+D.GaugeReferenceSliceFraction*Data.SegmentLength,Min,Max-1e-8),D.DetectReferenceDepthMeters,Detected,D.ReferencePointMeters,OnSurface,Width))
	{
		if (Detect || D.GaugeAnchorMode==ERailwayRailMeshGaugeAnchor::DeriveFromMesh)
			return Fail(TEXT("NoGaugeFaceAtMeasurementDepth: check axes, units, slice and detection depth."));
		Log.Add(TEXT("Explicit gauge anchor in use. Crown could not be detected."));
	}
	if (Detect)
	{
		Log.Add(FString::Printf(TEXT("Synthetic e = G + 50 mm, zero inclination: 2w0 - e = %.6g mm at detection depth."),1000*(Width-.05)));
		return true;
	}
	if (!OnSurface) Log.Add(TEXT("ReferencePointNotOnSurface: verify crown using Detect."));
	TArray<int32> Starts, Ends;
	for (int32 I=0; I<L.Positions.Num(); ++I)
	{
		auto& P=L.Positions[I];
		P-=FVector3f(float(Start),float(D.ReferencePointMeters.X),float(D.ReferencePointMeters.Y));
		uint8 Flag=0;
		if (FMath::Abs(P.X)<=Tol) { P.X=0; Flag=1; Starts.Add(I); }
		else if (FMath::Abs(P.X-Data.SegmentLength)<=Tol) { P.X=float(Data.SegmentLength); Flag=2; Ends.Add(I); }
		L.SeamFlags.Add(Flag);
	}
	if (!Starts.Num() || !Ends.Num()) return Fail(TEXT("SeamPositionMismatch: missing segment endpoint."));
	TSet<int32> Matched;
	TOptional<int32> Tiles;
	for (auto E : Ends)
	{
		const TCHAR* Error=TEXT("SeamPositionMismatch: end has no corresponding start.");
		for (auto S : Starts)
		{
			auto P=L.Positions[S]; P.X=float(Data.SegmentLength);
			if (!P.Equals(L.Positions[E],float(Tol))) continue;
			Error=TEXT("SeamMaterialMismatch");
			if (SlotIds[S]!=SlotIds[E]) continue;
			Error=TEXT("SeamNormalOrUvMismatch: check normals, V and additional UVs.");
			if (FVector3f::DotProduct(L.Normals[S],L.Normals[E])<FMath::Cos(D.SeamNormalToleranceRadians) ||
				FMath::Abs(L.UV0[S].Y-L.UV0[E].Y)>1e-5 ||
				(L.UV1.Num() && !L.UV1[S].Equals(L.UV1[E],1e-5f)) || (L.UV2.Num() && !L.UV2[S].Equals(L.UV2[E],1e-5f))) continue;
			const bool Imported=D.UvMode==ERailwayRailMeshUv::Imported;
			const float Span=Imported?L.UV0[E].X-L.UV0[S].X:0.f;
			Error=TEXT("SeamUvSpanNotInteger: use a consistent whole number of tiles.");
			if (!FMath::IsFinite(Span) || FMath::Abs(Span)>1.e6f || FMath::Abs(Span-FMath::RoundToFloat(Span))>1.e-5 ||
				(Tiles.IsSet() && Tiles.GetValue()!=FMath::RoundToInt(Span))) continue;
			Tiles=FMath::RoundToInt(Span);
			L.Positions[E]=P; L.Normals[E]=L.Normals[S]; L.TangentsAndSigns[E]=L.TangentsAndSigns[S];
			L.UV0[E].Y=L.UV0[S].Y;
			if (Imported) L.UV0[E].X=L.UV0[S].X+float(Tiles.GetValue());
			if (L.UV1.Num()) L.UV1[E]=L.UV1[S];
			if (L.UV2.Num()) L.UV2[E]=L.UV2[S];
			Matched.Add(S);
			Error=nullptr;
			break;
		}
		if (Error) return Fail(Error);
	}
	for (auto S : Starts)
		if (!Matched.Contains(S) && !Starts.ContainsByPredicate([&](int32 J){
			return Matched.Contains(J) && L.Positions[S].Equals(L.Positions[J],float(Tol)) && SlotIds[S]==SlotIds[J] &&
				L.UV0[S].Equals(L.UV0[J],1e-5f) && L.Normals[S].Equals(L.Normals[J],1e-5f);
		})) return Fail(TEXT("SeamPositionMismatch: start has no corresponding end."));
	Data.UvSpanTiles=Tiles.GetValue();
	FBox3f Bounds(ForceInit);
	TSet<float> Slices;
	for (auto P : L.Positions) { Bounds+=P; Slices.Add(P.X); }
	Data.BoundsMin=Bounds.Min; Data.BoundsMax=Bounds.Max;
	Data.SourceSlices=Slices.Array(); Data.SourceSlices.Sort();
	for (int32 I=0; I<L.Indices.Num(); I+=3)
	{
		auto A=L.Indices[I], B=L.Indices[I+1], C=L.Indices[I+2];
		if (L.SeamFlags[A]&L.SeamFlags[B]&L.SeamFlags[C]) return Fail(TEXT("FaceInSeamPlane: remove end caps."));
		auto Face=FVector3f::CrossProduct(L.Positions[C]-L.Positions[A],L.Positions[B]-L.Positions[A]);
		if (Face.SizeSquared()<1e-24f) return Fail(TEXT("DegenerateTriangle: remove zero-area faces."));
		if (FVector3f::DotProduct(Face,L.Normals[A]+L.Normals[B]+L.Normals[C])<=0)
			return Fail(TEXT("WindingNormalMismatch: check source orientation and normals."));
	}
	return true;
}
}

namespace RailwayMeshEditor
{
bool Read(const FDef& D, UStaticMesh& M, FData& Data, FVector2D& Point, TArray<FString>& Log, bool Detect)
{
	double Width=0;
	if (!ReadLevel(D,M,Data,Point,Log,Detect,D.SourceLodIndex,Width)) return false;
	if (Detect) return true;
	for (const auto& Lod : D.AdditionalSourceLods)
	{
		auto* Source=Lod.SourceMesh.IsNull() ? &M : Lod.SourceMesh.LoadSynchronous();
		if (!Source)
		{
			Log.Add(TEXT("Error: SourceMeshUnavailable for additional LOD."));
			return false;
		}
		FData Extra;
		FVector2D CrownPoint=FVector2D::ZeroVector;
		double OtherWidth=0;
		if (!ReadLevel(D,*Source,Extra,CrownPoint,Log,false,Lod.SourceLodIndex,OtherWidth)) return false;
		if (Extra.MaterialSlotNames!=Data.MaterialSlotNames || Extra.UvSpanTiles!=Data.UvSpanTiles ||
			Extra.SegmentLength!=Data.SegmentLength || !Point.Equals(CrownPoint,D.SeamToleranceMeters) ||
			FMath::Abs(OtherWidth-Width)>D.SeamToleranceMeters)
		{
			Log.Add(TEXT("Error: Additional LOD must preserve slots, UV repeat, length, crown and gauge width."));
			return false;
		}
		Data.Lods.Add(MoveTemp(Extra.Lods[0]));
	}
	return true;
}

bool Execute(FDef& D, bool Detect)
{
	FScopedTransaction Transaction(Detect?NSLOCTEXT("Railway","Detect","Detect reference point"):NSLOCTEXT("Railway","Convert","Convert rail mesh"));
	D.Modify();
	D.ConversionReport.Reset();
	auto* Source=D.SourceMesh.LoadSynchronous();
	FData Data;
	FVector2D Point=FVector2D::ZeroVector;
	if (!Source) D.ConversionReport.Add(TEXT("Error: SourceMeshUnavailable. Assign an imported static mesh."));
	const bool Valid=Source && Read(D,*Source,Data,Point,D.ConversionReport,Detect);
	if (Valid && Detect)
	{
		D.ReferencePointMeters=Point;
		D.ConversionReport.Add(FString::Printf(TEXT("Detected crown (%.8g, %.8g) m"),Point.X,Point.Y));
	}
	else if (Valid)
	{
		D.SourceRevision=Revision(D,*Source);
		D.CompiledDataHash=ContentHash(Data);
		D.SourceContentHash=FMD5::HashAnsiString(*(D.SourceRevision+D.CompiledDataHash));
		D.Compiled=MoveTemp(Data);
		D.ConverterVersion=FDef::CurrentConverterVersion;
		D.CompiledFormatVersion=FDef::CurrentFormatVersion;
		D.UpdateSummary();
		D.ConversionReport.Add(TEXT("Conversion successful."));
	}
	if (!Valid) UE_LOG(LogTemp,Warning,TEXT("Conversion rejected for %s (%s)"),*D.GetPathName(),*D.ConversionReport.Last());
	D.PostEditChange();
	return Valid;
}
}
bool URailwayRailMeshConversionLibrary::ConvertRailMesh(URailwayRailMeshDefinition& D)
{
	return RailwayMeshEditor::Execute(D,false);
}
bool URailwayRailMeshConversionLibrary::DetectReferencePoint(URailwayRailMeshDefinition& D)
{
	return RailwayMeshEditor::Execute(D,true);
}
ERailwayConversionState URailwayRailMeshConversionLibrary::GetConversionState(const URailwayRailMeshDefinition& D,bool Full)
{
	using namespace RailwayMeshEditor;
	using E=ERailwayConversionState;
	if (D.ConversionReport.Num() && D.ConversionReport.Last().StartsWith(TEXT("Error:"))) return E::Failed;
	if (!D.Compiled.Lods.Num()) return E::NotConverted;
	auto* M=D.SourceMesh.LoadSynchronous();
	if (!M || D.ConverterVersion!=FDef::CurrentConverterVersion || D.CompiledFormatVersion!=FDef::CurrentFormatVersion ||
		D.SourceRevision!=Revision(D,*M)) return E::OutOfDate;
	if (Full)
	{
		TArray<FString> Log;
		FData Data;
		FVector2D Point=FVector2D::ZeroVector;
		if (!Read(D,*M,Data,Point,Log,false) ||
			D.SourceContentHash!=FMD5::HashAnsiString(*(D.SourceRevision+ContentHash(Data)))) return E::OutOfDate;
	}
	return E::UpToDate;
}
