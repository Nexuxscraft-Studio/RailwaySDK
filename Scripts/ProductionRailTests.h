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
