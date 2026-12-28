#pragma once
#include "RenderGeometry/SamplingInternal.h"
#include <thread>

namespace
{
void CheckProductionMesh(const FTrackAlignment& A, bool Parallel)
{
	FCompiledTrackVisual V;
	FRenderReport Report;
	V.Gauge={1,.014,1.05};
	REQUIRE(CompileRailProfile(SyntheticRailA(),{std::atan(.025),.005},V.Gauge,
		{.001,.004},V.Rail.emplace(),Report)==Status::Ok);
	const auto& P=V.Rail->Lods.front();
	REQUIRE(P.Ring.size()==28 && P.Strips.size()==16);
	std::vector<FCrossSectionPoint> Points;
	for (double Side : {1.,-1.})
		for (auto Strip : P.Strips)
			for (auto J : {Strip.Out,Strip.In})
				Points.push_back({Side*P.Ring[J].W,P.Ring[J].Z,EAnchor::Track});

	std::vector<FChunkRange> C;
	REQUIRE(PartitionAlignment(A,{},C,Report)==Status::Ok && !C.empty());
	// RR-S-BED-01..03. Synthetic open surface; compare canonical endpoints
	// with independently recovered yaw and slope axes in route space.
	auto WithBed = V;
	auto Bed = SyntheticBedA();
	Bed.RegionCount = 2;
	Bed.TopSurface[0].Region = 1;
	Bed.TopSurface[2].Edge = EProfileEdge::Soft;
	Bed.TileAlong = 2.7;
	WithBed.TrackbedMaterialBase = 2;
	REQUIRE(CompileTrackbed(Bed,V.Rail->SeatDepth,.15,WithBed.Trackbed.emplace(),Report)==Status::Ok);
	const auto& BedRing = WithBed.Trackbed->Ring;
	for (const auto& Chunk : C)
	{
		FRenderMeshBuffers M, Repeat, Combined;
		FSamplingStats Stats;
		REQUIRE(BuildChunkMesh(A,WithBed,{&Chunk,0,false,true},M,Stats,Report)==Status::Ok);
		REQUIRE(BuildChunkMesh(A,WithBed,{&Chunk,0,false,true},Repeat,Stats,Report)==Status::Ok);
		REQUIRE(M.Positions==Repeat.Positions && M.Normals==Repeat.Normals && M.Indices==Repeat.Indices);
		REQUIRE(M.Sections.size()==2 && M.Sections.back().MaterialSlot==3);
		REQUIRE(BuildChunkMesh(A,WithBed,{&Chunk,0,true,true},Combined,Stats,Report)==Status::Ok);
		REQUIRE(Combined.Sections.back().MaterialSlot==3 && Combined.VertexCount()>M.VertexCount());
		for (auto S : {Chunk.S0,Chunk.S1})
		{
			const auto F=A.EvaluateTrackFrame(S).Value;
			const auto Level=MakeTrackBasis(F.Heading,F.Pitch,0);
			const auto Right=Normalize(Cross({0,0,1},F.Basis.T));
			const auto Up=Cross(F.Basis.T,Right);
			REQUIRE(Length(Level.R-Right)<1e-15 && Length(Level.U-Up)<1e-15);
			// The end faces of the free ends follow behind the surface, four points for each strip.
			const size_t Faces=(size_t(Chunk.bFirst)+size_t(Chunk.bLast))*4*WithBed.Trackbed->Strips.size();
			const size_t Start=S==Chunk.S0?0:M.VertexCount()-Faces-BedRing.size();
			for (size_t J=0;J<BedRing.size();++J)
			{
				const auto& Q=BedRing[J];
				const auto X=Q.Anchor==EAnchor::Level ? F.ReferencePoint+Right*Q.W+Up*Q.Z :
					F.Origin+F.Basis.R*Q.W+F.Basis.U*Q.Z;
				const auto K=3*(Start+J);
				const FTrackVec3 Actual{M.Positions[K],M.Positions[K+1],M.Positions[K+2]};
				REQUIRE(Length(Actual-(X-M.Origin))<1e-5);
				const FTrackVec3 N{M.Normals[K],M.Normals[K+1],M.Normals[K+2]};
				REQUIRE(std::abs(Length(N)-1)<1e-6 && Dot(N,Up)>0);
				const double Phase=F.Distance.Value/Bed.TileAlong-M.UV0[2*(Start+J)];
				REQUIRE(std::abs(Phase-std::round(Phase))<1e-5);
			}
		}
	}
	std::puts("RR-S-BED-01..03 synthetic level, shoulders, axes and shared chunks passed");
	std::puts("RR-S-MESH-04 checking reference distance, perimeter and scaled LOD seams");
	auto Build=[&](size_t I){
		FRenderMeshBuffers M;
		FSamplingStats Stats;
		FRenderReport R;
		REQUIRE(BuildChunkMesh(A,V,{&C[I],0,true,false},M,Stats,R)==Status::Ok);
		REQUIRE(!R.HasErrors() && !Stats.ToleranceNotMet);
		return M;
	};
	std::vector<FRenderMeshBuffers> Baseline;
	std::vector<FTrackVec3> Previous;
	double LastU=0;
	for (size_t I=0; I<C.size(); ++I)
	{
		auto& M=Baseline.emplace_back(Build(I));
		auto Scaled=V;
		Scaled.RailTileAlong=2.75;
		Scaled.RailTileAcross=.375;
		Scaled.Settings.Lods.push_back({.004, .05235987755982989, 16, .01, 24});
		FRenderMeshBuffers Reduced;
		FSamplingStats ReducedStats;
		FRenderReport ReducedReport;
		REQUIRE(BuildChunkMesh(A,Scaled,{&C[I],1,true,false},Reduced,ReducedStats,ReducedReport)==Status::Ok);
		REQUIRE(Reduced.VertexCount()<M.VertexCount());
		for (const auto& Batch : Reduced.Sections)
			for (size_t J=Batch.FirstIndex; J<Batch.FirstIndex+Batch.IndexCount; ++J)
				REQUIRE(Reduced.UV1[2*Reduced.Indices[J]]==Batch.MaterialSlot);
		const auto& Coarse=Scaled.Rail->Lods[1];
		const size_t SideVertices=Reduced.VertexCount()/2-(C[I].bFirst+C[I].bLast)*Coarse.Strips.size();
		for (bool End : {false,true})
		{
			const auto& Section=(End ? C[I].bLast : C[I].bFirst) ? Coarse : P;
			const double D=(End ? C[I].D1 : C[I].D0).Value;
			for (size_t J=0; J<Section.Ring.size(); ++J)
			{
				const size_t K=2*((End ? SideVertices-Section.Ring.size() : 0)+J);
				const double U=D/Scaled.RailTileAlong-std::floor(C[I].D0.Value/Scaled.RailTileAlong);
				REQUIRE(std::abs(Reduced.UV0[K]-U)<1e-6*std::max(1.,std::abs(U)));
				REQUIRE(std::abs(Reduced.UV0[K+1]-Section.Ring[J].Perimeter/Scaled.RailTileAcross)<1e-6);
				REQUIRE(Reduced.UV1[K]==Section.Ring[J].Region);
				if (&Section==&P)
				{
					const size_t FullSide=M.VertexCount()/2-(C[I].bFirst+C[I].bLast)*P.Strips.size();
					const size_t Id=(End ? FullSide-P.Ring.size() : 0)+J;
					for (size_t Axis=0; Axis<3; ++Axis)
						REQUIRE(Reduced.Positions[3*(K/2)+Axis]==M.Positions[3*Id+Axis]);
				}
			}
		}
		std::vector<FStation> S;
		FSamplingStats Stats;
		REQUIRE(SampleWithBudget(A,C[I].S0,C[I].S1,Points,V.Settings.Lods[0],
			S,Stats,Report,V.Settings.MaxStationsPerChunk,true)==Status::Ok);
		REQUIRE(S.size()>=2 && S.front().Value==C[I].S0.Value && S.back().Value==C[I].S1.Value);
		const size_t Caps=size_t(C[I].bFirst)+size_t(C[I].bLast);
		const size_t Count=2*(S.size()*P.Ring.size()+Caps*16);
		REQUIRE(M.VertexCount()==Count && M.Positions.size()==3*Count);
		REQUIRE(M.Normals.size()==3*Count && M.Tangents.size()==3*Count && M.BinormalSigns.size()==Count);
		REQUIRE(M.UV0.size()==2*Count && M.UV1.size()==2*Count);
		REQUIRE(M.Indices.size()==2*(6*(S.size()-1)*16+3*Caps*14));
		size_t Offset=0;
		for (auto Section : M.Sections)
		{
			REQUIRE(Section.FirstIndex==Offset && Section.IndexCount%3==0);
			Offset+=Section.IndexCount;
		}
		REQUIRE(Offset==M.Indices.size());
		auto Vec=[&](const auto& B,size_t J){
			REQUIRE(J<Count);
			return FTrackVec3{B[3*J],B[3*J+1],B[3*J+2]};
		};
		for (size_t J=0; J<Count; ++J)
		{
			auto N=Vec(M.Normals,J), T=Vec(M.Tangents,J);
			REQUIRE(std::abs(Length(N)-1)<1e-6 && std::abs(Length(T)-1)<1e-6);
			REQUIRE(std::abs(Dot(N,T))<1e-6 && std::abs(M.BinormalSigns[J])==1);
			if (J>=2*S.size()*P.Ring.size())
			{
				const bool Start=C[I].bFirst && (!C[I].bLast || (J-2*S.size()*P.Ring.size())%32<16);
				auto F=A.EvaluateTrackFrame(Start?S.front():S.back()).Value;
				REQUIRE(Dot(N,F.Basis.T)*(Start?-1:1)>.999999);
				REQUIRE(Dot(Cross(N,T),F.Basis.U)*M.BinormalSigns[J]>.999999);
			}
		}
		for (size_t J=0; J<M.Indices.size(); J+=3)
		{
			auto B=Vec(M.Positions,M.Indices[J]);
			auto N=Cross(Vec(M.Positions,M.Indices[J+2])-B,Vec(M.Positions,M.Indices[J+1])-B);
			for (size_t K=0; K<3; ++K) REQUIRE(Dot(N,Vec(M.Normals,M.Indices[J+K]))>.5*Length(N));
		}
		if (I)
		{
			double Diff=LastU-M.UV0[0];
			REQUIRE(std::abs(Diff-std::round(Diff))<=1e-5);
		}
		LastU=M.UV0[2*(S.size()-1)*P.Ring.size()];
		for (size_t K=0; K<S.size(); ++K)
		{
			auto Endpoint=[&](FStation Station){
				auto F=A.EvaluateTrackFrame(Station).Value;
				const auto Before=A.EvaluateTrackFrame(Station,ETrackSide::Before).Value.Basis;
				if (Station.Value>0 && Station.Value<A.GetHorizontalLength() && Length(F.Basis.T-Before.T)>1e-6)
				{
					auto Mitre=[](auto X,auto Y){return (X+Y)*(1./(1.+Dot(X,Y)));};
					F.Basis.R=Mitre(F.Basis.R,Before.R);
					F.Basis.U=Mitre(F.Basis.U,Before.U);
				}
				return F;
			};
			auto F=Endpoint(S[K]);
			const double U=A.StationToDistance(S[K]).Value.Value-std::floor(C[I].D0.Value);
			std::vector<FTrackVec3> Ring;
			for (size_t Side=0; Side<2; ++Side)
				for (size_t J=0; J<P.Ring.size(); ++J)
				{
					const auto& E=P.Ring[J];
					const size_t Id=(Side*S.size()+K)*P.Ring.size()+J;
					const double Sign=Side?-1.:1.;
					const auto World=F.Origin+F.Basis.R*(Sign*E.W)+F.Basis.U*E.Z;
					if (!K && I) REQUIRE(Length(World-Previous.at(Ring.size()))==0);
					Ring.push_back(World);
					auto Local=(F.Origin-M.Origin)+F.Basis.R*(Sign*E.W)+F.Basis.U*E.Z;
					auto Actual=Vec(M.Positions,Id);
					REQUIRE(Actual.X==float(Local.X) && Actual.Y==float(Local.Y) && Actual.Z==float(Local.Z));
					REQUIRE(M.BinormalSigns[Id]==-Sign);
					REQUIRE(Dot(Vec(M.Normals,Id),F.Basis.R*(Sign*E.NU)+F.Basis.U*E.NV)>.999999);
					REQUIRE(std::abs(M.UV0[Id*2]-U)<=1e-6*std::max(1.,std::abs(U)));
					REQUIRE(std::abs(M.UV0[Id*2+1]-E.Perimeter)<=1e-6);
					REQUIRE(M.UV1[Id*2]==E.Region && std::abs(M.UV1[Id*2+1]-E.Perimeter/P.Perimeter)<=1e-6);
				}
			if (K+1==S.size()) Previous=std::move(Ring);
			if (!K) continue;
			auto L=Endpoint(S[K-1]);
			auto At=[](const FTrackFrame& Frame, FCrossSectionPoint Pnt){
				return Frame.Origin+Frame.Basis.R*Pnt.W+Frame.Basis.U*Pnt.Z;
			};
			// Both diagonals and longitudinal edges, including grade/cant transitions.
			for (int Step=1; Step<16; ++Step)
			{
				const double T=Step/16.;
				auto Mid=A.EvaluateTrackFrame(FStation(std::lerp(S[K-1].Value,S[K].Value,T))).Value;
				for (size_t J=0; J<Points.size(); ++J)
					for (auto B : {Points[J],Points[J^1]})
					{
						auto D=Points[J];
						auto Ref=At(Mid,{std::lerp(D.W,B.W,T),std::lerp(D.Z,B.Z,T),EAnchor::Track});
						REQUIRE(Length(At(L,D)*(1-T)+At(F,B)*T-Ref)<=.001);
					}
			}
		}
	}
	if (Parallel)
	{
		std::vector<std::jthread> Jobs;
		for (size_t J=0; J<8; ++J) Jobs.emplace_back([&,J]{
			size_t I=(7-J)%C.size();
			auto B=Build(I);
			const auto& M=Baseline[I];
			REQUIRE(B.Positions==M.Positions && B.Indices==M.Indices && B.Normals==M.Normals &&
				B.Tangents==M.Tangents && B.BinormalSigns==M.BinormalSigns && B.UV0==M.UV0 && B.UV1==M.UV1);
		});
	}
}

void TestProductionRails()
{
	FTrackBuildReport R;
	FRenderReport Report;
	auto D=Synth(1,0,ECantPivot::Centerline);
	auto A=FTrackAlignmentBuilder::Build(D,{},R);
	REQUIRE(A);
	CheckProductionMesh(*A,true);
	{
		auto Kilometer = D;
		Kilometer.Horizontal.back() = {{1,9},EHorizontalElementType::Straight,740,0,0,{},0};
		Kilometer.Profile.back()={1000,10.45,0};
		Kilometer.Cant.back()={1000,0};
		FTrackBuildReport Check;
		auto LongRoute = FTrackAlignmentBuilder::Build(Kilometer,{},Check);
		REQUIRE(LongRoute && std::abs(LongRoute->GetHorizontalLength()-1000.)<1e-8);
		FCompiledTrackVisual LongVisual;
		LongVisual.Gauge={1,.014,1.05};
		REQUIRE(CompileRailProfile(SyntheticRailA(),{std::atan(.025),.005},LongVisual.Gauge,
			{.001,.004},LongVisual.Rail.emplace(),Report)==Status::Ok);
		std::vector<FChunkRange> Ranges;
		REQUIRE(PartitionAlignment(*LongRoute,{},Ranges,Report)==Status::Ok && Ranges.size()==5);
		LongVisual.RailTileAlong=2.75;
		LongVisual.RailTileAcross=.375;
		const auto& Outline=LongVisual.Rail->Lods.front();
		for (const auto& Range : Ranges)
		{
			std::vector<FStation> Stations;
			FChunkMeshRequest Request{&Range,0,true,false};
			std::vector<FCrossSectionPoint> Samples;
			for (double Side : {1.,-1.})
				for (auto Strip : Outline.Strips)
					for (auto J : {Strip.Out,Strip.In})
						Samples.push_back({Side*Outline.Ring[J].W,Outline.Ring[J].Z,EAnchor::Track});
			FSamplingStats Stats;
			FRenderMeshBuffers Mesh;
			REQUIRE(BuildChunkMesh(*LongRoute,LongVisual,Request,Mesh,Stats,Report)==Status::Ok);
			REQUIRE(SampleWithBudget(*LongRoute,Range.S0,Range.S1,Samples,LongVisual.Settings.Lods.front(),
				Stations,Stats,Report,LongVisual.Settings.MaxStationsPerChunk,true)==Status::Ok);
			REQUIRE(Stations.size()>=2 && Stations.front().Value==Range.S0.Value && Stations.back().Value==Range.S1.Value);
			for (size_t I=0; I<Stations.size(); ++I)
			{
				const double Distance=LongRoute->StationToDistance(Stations[I]).Value.Value;
				const double U=Distance/2.75-std::floor(Range.D0.Value/2.75);
				for (size_t Side=0; Side<2; ++Side)
					for (size_t J=0; J<Outline.Ring.size(); ++J)
					{
						const size_t K=2*((Side*Stations.size()+I)*Outline.Ring.size()+J);
						REQUIRE(std::abs(Mesh.UV0.at(K)-U)<=1.e-6*std::max(1.,std::abs(U)));
						REQUIRE(std::abs(Mesh.UV0.at(K+1)-Outline.Ring[J].Perimeter/.375)<=1.e-6);
					}
			}
		}
		// MATHEMATICS section7 specifies a component-wise bound. At 600 m the two
		// large local coordinates round in opposite directions. Preserve the
		// stricter short-route Euclidean check in CheckProductionMesh above.
		auto Bed = SyntheticBedA();
		Bed.RegionCount=2;
		Bed.TopSurface[0].Region=1;
		Bed.TopSurface[2].Edge=EProfileEdge::Soft;
		Bed.TileAlong=2.7;
		LongVisual.TrackbedMaterialBase=2;
		REQUIRE(CompileTrackbed(Bed,LongVisual.Rail->SeatDepth,.15,LongVisual.Trackbed.emplace(),Report)==Status::Ok);
		double MaxError=0;
		for (const auto& Range : Ranges)
		{
			FSamplingStats Stats;
			FRenderMeshBuffers Mesh;
			REQUIRE(BuildChunkMesh(*LongRoute,LongVisual,{&Range,0,false,true},Mesh,Stats,Report)==Status::Ok);
			const auto Frame=LongRoute->EvaluateTrackFrame(Range.S1).Value;
			const auto Level=MakeTrackBasis(Frame.Heading,Frame.Pitch,0);
			const auto& Ring=LongVisual.Trackbed->Ring;
			for (size_t J=0; J<Ring.size(); ++J)
			{
				const auto& Q=Ring[J];
				const bool Flat=Q.Anchor==EAnchor::Level;
				const auto& Basis=Flat ? Level : Frame.Basis;
				const auto Local=((Flat ? Frame.ReferencePoint : Frame.Origin)-Mesh.Origin)+Basis.R*Q.W+Basis.U*Q.Z;
				const size_t Faces=(size_t(Range.bFirst)+size_t(Range.bLast))*4*LongVisual.Trackbed->Strips.size();
				const size_t K=3*(Mesh.VertexCount()-Faces-Ring.size()+J);
				const FTrackVec3 Actual{Mesh.Positions[K],Mesh.Positions[K+1],Mesh.Positions[K+2]};
				const auto Error=Actual-Local;
				REQUIRE(std::max({std::abs(Error.X),std::abs(Error.Y),std::abs(Error.Z)})<=1.5e-5);
				MaxError=std::max(MaxError,Length(Error));
			}
		}
		std::printf("1 km trackbed max endpoint vector error %.12g m\n",MaxError);
		std::puts("RR-VIS-05 supporting UV checks along 1000 m passed");
	}
	// RR-S-BED-04: synthetic formation clears at zero cant and clips at peak cant.
	for (auto Pivot : {ECantPivot::Centerline, ECantPivot::LowRail})
	{
		auto Route = FTrackAlignmentBuilder::Build(Synth(1,0,Pivot),{},R);
		REQUIRE(Route);
		FCompiledTrackVisual V;
		FRenderReport Diagnostics;
		REQUIRE(CompileRailProfile(SyntheticRailA(),{}, {1,.014,1.05},
			{.001,.004},V.Rail.emplace(),Diagnostics)==Status::Ok);
		V.Sleepers.emplace().Length=2;
		V.Sleepers->Height=.15;
		FTrackbedSectionDesc Bed;
		Bed.bSleeperBottomDatum=true;
		Bed.TopSurface={{-2,-.01,EAnchor::Level},{-1.3,.075},{1.3,.075},{2,-.01,EAnchor::Level}};
		REQUIRE(CompileTrackbed(Bed,V.Rail->SeatDepth,.15,V.Trackbed.emplace(),Diagnostics)==Status::Ok);
		std::vector<FChunkRange> Ranges;
		REQUIRE(PartitionVisualAlignment(*Route,V,Ranges,Diagnostics)==Status::Ok);
		REQUIRE(!Diagnostics.Issues.empty() && Diagnostics.Issues.back().Code==ERenderIssueCode::TrackbedClearance);
		REQUIRE(Diagnostics.Issues.back().Station==70);
	}
	std::vector<FStation> S;
	REQUIRE(A->SampleStations(FStation(0),FStation(290),1e300,1e300,S)==ETrackStatus::Ok);
	const double Expected[]={0,40,70,80,120,150,160,170,195,235,260,290};
	REQUIRE(S.size()==std::size(Expected));
	for (size_t I=0; I<S.size(); ++I) REQUIRE(S[I].Value==Expected[I]);
	std::vector<FChunkRange> C, Other;
	FChunkSettings Settings;
	auto Partition=[&](){REQUIRE(PartitionAlignment(*A,Settings,C,Report)==Status::Ok);};
	Partition();
	REQUIRE(C.size()==2 && C[0].S1.Value==200 && C[1].S0.Value==200 && C[1].S1.Value==290);
	std::vector<std::int32_t> Ids;
	FindChunks(C,FStation(200),FStation(200),Ids);
	REQUIRE(Ids.size()==2 && Ids[0]==0 && Ids[1]==1);
	for (int Edit=0; Edit<3; ++Edit)
	{
		auto Modified=D;
		if (Edit==0) Modified.Cant[8].Cant=.001;
		if (Edit==1) Modified.Profile.back().Elevation+=.01;
		if (Edit==2) Modified.StartPosition.X+=.01;
		auto B=FTrackAlignmentBuilder::Build(Modified,{},R);
		REQUIRE(B && PartitionAlignment(*B,Settings,Other,Report)==Status::Ok);
		REQUIRE(Other.size()==2 && C[1].GeometryHash!=Other[1].GeometryHash);
		if (!Edit) REQUIRE(C[0].GeometryHash==Other[0].GeometryHash);
	}
	Settings.TargetLength=70.02;
	Partition();
	REQUIRE(C.size()==5 && C[0].S1.Value==70 && C[1].S1.Value==140.04 && C[4].S1.Value==290);
	D.Cant.insert(D.Cant.begin()+3,FCantPointDesc{71,.055});
	A=FTrackAlignmentBuilder::Build(D,{},R);
	REQUIRE(A);
	Settings.TargetLength=70.5;
	Settings.SnapDistance=.6;
	Partition();
	REQUIRE(C.front().S1.Value==70);
	FCompiledTrackVisual V;
	V.Gauge={1,.014,1.05};
	REQUIRE(CompileRailProfile(SyntheticRailA(),{std::atan(.025),.005},V.Gauge,
		{.001,.004},V.Rail.emplace(),Report)==Status::Ok);
	V.Settings.Chunks.MaxVerticesPerChunk=4000;
	REQUIRE(PartitionVisualAlignment(*A,V,C,Report)==Status::Ok && C.size()>2);
	REQUIRE(PartitionVisualAlignment(*A,V,Other,Report)==Status::Ok && Other.size()==C.size());
	for (size_t I=0; I<C.size(); ++I)
	{
		REQUIRE(C[I].Index==int(I) && C[I].S0.Value==Other[I].S0.Value && C[I].S1.Value==Other[I].S1.Value);
		FSamplingStats Stats;
		FRenderMeshBuffers M;
		REQUIRE(BuildChunkMesh(*A,V,{&C[I],0,true,false},M,Stats,Report)==Status::Ok && M.VertexCount()<=4000);
	}
	auto Far=FTrackAlignmentBuilder::Build(Synth(1,500000,ECantPivot::LowRail),{},R);
	REQUIRE(Far);
	CheckProductionMesh(*Far,false);
	std::puts("Synthetic production rails, station chunks, seams, parallel rebuilds and diagonal checks passed");
}
}
