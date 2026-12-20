#pragma once
#include "RenderGeometry/Placement.h"
#include <chrono>
#include <random>

namespace
{
void TestPlacement(const FTrackAlignment& A, double Gauge)
{
	FCompiledTrackVisual V;
	FRenderReport R;
	V.Gauge = {Gauge,.014,Gauge+.05};
	REQUIRE(CompileRailProfile(SyntheticRailA(),{std::atan(.025),.005},V.Gauge,
		{.001,.004},V.Rail.emplace(),R)==Status::Ok);
	auto& L = V.Sleepers.emplace();
	L.Spacing = .65;
	L.Seed = 42;
	L.Variants.resize(2);
	L.Variants[1].AssetSlot = 1;
	auto& Fast = V.Fasteners.emplace_back();
	Fast.Asset.AssetSlot = 2;
	Fast.SeatOffsets = {{.08,.01},{-.08,.01}};
	FChunkRange C;
	C.D1 = A.StationToDistance(FStation(290)).Value;
	C.bLast = true;
	std::vector<FRenderInstance> Base, S, F;
	REQUIRE(PlaceSleepers(A,V,C,Base,R)==Status::Ok && Base.size()==447);
	REQUIRE(PlaceFasteners(V,Base,F,R)==Status::Ok && F.size()==4*Base.size());
	for (size_t I=0; I<Base.size(); ++I)
	{
		const auto& B = Base[I];
		const auto Station = A.DistanceToStation(FTrackDistance(static_cast<double>(I)*L.Spacing)).Value;
		const auto Frame = A.EvaluateTrackFrame(Station).Value;
		REQUIRE(Length(B.Position-(Frame.Origin-Frame.Basis.U*V.Rail->SeatDepth))<=1e-12);
		REQUIRE(Length(B.Basis.T-Frame.Basis.T)<=1e-12 && Length(B.Basis.R-Frame.Basis.R)<=1e-12 &&
			Length(B.Basis.U-Frame.Basis.U)<=1e-12);
		for (size_t J=0; J<4; J+=2)
		{
			const auto& Left = F[I*4+J];
			const auto& Right = F[I*4+J+1];
			REQUIRE(Length(Left.Basis.T+B.Basis.T)<=1e-12 && Length(Left.Basis.R+B.Basis.R)<=1e-12);
			REQUIRE(Length((Left.Position+Right.Position)*.5-(B.Position+B.Basis.U*.01))<=1e-12);
			REQUIRE(Length((Right.Position-Left.Position)*.5-B.Basis.R*(V.Rail->FootCentreLateral+Fast.SeatOffsets[J/2][0]))<=1e-12);
		}
	}
	const double End = C.D1.Value;
	if (Gauge==1)
	{
		std::mt19937 Gen(4001);
		for (int Trial=0; Trial<1000; ++Trial)
		{
			std::vector<double> Cuts;
			for (int J=0; J<10; ++J)
				Cuts.push_back(std::uniform_real_distribution<double>(0,End)(Gen));
			const double Tie = (Trial%447)*L.Spacing;
			Cuts.push_back(Tie);
			Cuts.push_back(A.StationToDistance(A.DistanceToStation(FTrackDistance(Tie)).Value).Value.Value);
			Cuts.push_back(End);
			std::sort(Cuts.begin(),Cuts.end());
			C.D0 = FTrackDistance(0);
			size_t I=0;
			for (double D : Cuts)
			{
				C.D1 = FTrackDistance(D);
				C.bLast = D==End;
				REQUIRE(PlaceSleepers(A,V,C,S,R)==Status::Ok);
				for (const auto& B : S)
				{
					REQUIRE(I<Base.size() && Base[I].GridIndex==B.GridIndex && Base[I].AssetSlot==B.AssetSlot);
					REQUIRE(Length(Base[I].Position-B.Position)==0);
					++I;
				}
				C.D0 = C.D1;
			}
			REQUIRE(I==Base.size());
		}
		C.D0 = FTrackDistance(0);
		C.D1 = A.StationToDistance(FStation(200)).Value;
		C.bLast = false;
		const auto Start = std::chrono::steady_clock::now();
		for (int I=0; I<100; ++I)
		{
			REQUIRE(PlaceSleepers(A,V,C,S,R)==Status::Ok);
			REQUIRE(PlaceFasteners(V,S,F,R)==Status::Ok);
		}
		const double Ms = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-Start).count()/100;
		std::printf("RR-S-SLEEPER-01..03 PASS, PT-02 200 m mean %.4f ms, %zu sleepers %zu fasteners %zu payload bytes\n",
			Ms,S.size(),F.size(),(S.size()+F.size())*sizeof(FRenderInstance));
	}
	V.RailMesh.emplace().SeatDepth = V.Rail->SeatDepth;
	V.RailMesh->FootCentreLateral = V.Rail->FootCentreLateral;
	V.Rail.reset();
	L.GridOffset = 1.25;
	L.Spacing = .5;
	REQUIRE(PlaceSleepers(A,V,C,S,R)==Status::Ok && S.front().GridIndex==-2);
	REQUIRE(PlaceFasteners(V,S,F,R)==Status::Ok && F.size()==4*S.size());
	L.Spacing = 0;
	REQUIRE(PlaceSleepers(A,V,C,S,R)==Status::InvalidInput && S.empty());
}
}
