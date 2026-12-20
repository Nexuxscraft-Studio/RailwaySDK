#pragma once
#include "RenderGeometry/RenderHash.h"
#include "RenderGeometry/RailMeshDeform.h"
#include <chrono>
#include <map>
#include <random>
#include <set>

namespace
{
FRailMeshDesc SynthPrism(float Length, int Tier=1, int Slices=2)
{
	FRailMeshDesc M;
	M.Id="SYNTH_RailMesh";
	M.SegmentLength=Length;
	auto& L=M.Lods.emplace_back();
	L.Uvs.resize(3);
	FCompiledRail Profile;
	FRenderReport Report;
	REQUIRE(CompileRailProfile(SyntheticRailA(),{},{1,.014,1.05},{.001,.004},Profile,Report)==Status::Ok);
	auto Section=Profile.Lods[0];
	if (Tier!=1)
	{
		Section={};
		const int N=Tier==0?4:Tier==2?64:100;
		std::vector<std::array<double,2>> Points;
		for (int I=0;I<N;++I)
		{
			const int Q=I*4/N;
			const double T=double(I*4)/N-Q;
			Points.push_back({Q==0?.025:Q==1?.025-.05*T:Q==2?-.025:-.025+.05*T,
							  Q==0?.1*(T-1):Q==1?0.:Q==2?-.1*T:-.1});
		}
		for (int I=0;I<N;++I)
		{
			auto A=Points[I], B=Points[(I+1)%N];
			double U=B[0]-A[0], V=B[1]-A[1], H=std::hypot(U,V);
			auto J=static_cast<std::uint16_t>(Section.Ring.size());
			Section.Strips.push_back({J,std::uint16_t(J+1),std::uint8_t(Tier==3?I%3:0)});
			for (auto P:{A,B})
				Section.Ring.push_back({0,.525+P[0],P[1],V/H,-U/H,U/H,V/H,double(J)/N,0,EAnchor::Track});
		}
	}
	const auto Step=std::uint32_t(Section.Ring.size());
	std::map<std::uint16_t,std::vector<std::uint32_t>> Groups;
	for (int I=0;I<Slices;++I)
	{
		double T=double(I)/(Slices-1);
		if (Tier==3) T*=T;
		const float X=float(T*Length);
		for (const auto& R:Section.Ring)
		{
			L.Positions.push_back({X,float(R.W-.525),float(R.Z)});
			L.Normals.push_back({0,float(R.NU),float(R.NV)});
			L.TangentsAndSigns.push_back({1,0,0,-1});
			L.SeamFlags.push_back(I==0?1:I+1==Slices?2:0);
			L.Uvs[0].push_back({float(T),float(R.Perimeter)});
			L.Uvs[1].push_back({float(R.W-.525),float(R.Z)});
			L.Uvs[2].push_back({0,.75f});
			L.Colors.push_back({std::uint8_t(std::lround(255*T)),0,0,255});
		}
		if (I)
			for (auto E:Section.Strips)
			{
				auto& G=Groups[E.Region];
				auto D=I*Step+E.Out, C=I*Step+E.In;
				G.insert(G.end(),{D-Step,C,C-Step,D-Step,D,C});
			}
	}
	for (const auto& [Slot,G]:Groups)
	{
		L.Sections.push_back({std::uint32_t(L.Indices.size()),std::uint32_t(G.size()),Slot});
		L.Indices.insert(L.Indices.end(),G.begin(),G.end());
	}
	return M;
}

FTrackVec3 Vec(const std::vector<float>& P,size_t I) { return {P[3*I],P[3*I+1],P[3*I+2]}; }
// World-space edges on a chunk cut must pair after the local float conversion.
// All other edges (including end caps) must pair exactly within their chunk.
void CheckTube(const std::vector<FRenderMeshBuffers>& Meshes)
{
	using Point=std::array<double,3>;
	using Edge=std::pair<Point,Point>;
	std::vector<Edge> Open;
	for (const auto& Mesh:Meshes)
	{
		std::map<Edge,int> Counts;
		for (size_t I=0;I<Mesh.Indices.size();I+=3)
		{
			auto At=[&](size_t J) {
				auto P=Mesh.Origin+Vec(Mesh.Positions,Mesh.Indices[I+J%3]);
				return Point{P.X,P.Y,P.Z};
			};
			for (size_t J=0;J<3;++J)
			{
				auto P=At(J), Q=At(J+1);
				if (Q<P) std::swap(P,Q);
				++Counts[{P,Q}];
			}
		}
		for (const auto& [E,N]:Counts)
		{
			REQUIRE(N==1 || N==2);
			if (N==1) Open.push_back(E);
		}
	}
	auto Near=[](Point P,Point Q){
		return std::hypot(P[0]-Q[0],P[1]-Q[1],P[2]-Q[2])<=5e-5;
	};
	while (!Open.empty())
	{
		auto E=Open.back();
		Open.pop_back();
		auto Match=std::find_if(Open.begin(),Open.end(),[&](Edge F){
			return (Near(E.first,F.first) && Near(E.second,F.second)) ||
				   (Near(E.first,F.second) && Near(E.second,F.first));
		});
		REQUIRE(Match!=Open.end());
		Open.erase(Match);
	}
}

void CheckCustomChord(const FTrackAlignment& A,const FCompiledRailMesh& Rail,
					  const FRenderMeshBuffers& B,double Anchor,double& Worst)
{
	for (size_t I=0;I<B.Indices.size();I+=3)
		for (size_t J=0;J<3;++J)
		{
			auto P=B.Indices[I+J], Q=B.Indices[I+(J+1)%3];
			if (std::abs(B.UV0[P*2]-B.UV0[Q*2])<1e-5) continue;
			auto Average=[&](const std::vector<float>& UV,size_t K){
				return (double(UV[2*P+K])+UV[2*Q+K])*.5;
			};
			const double Distance=Anchor+Average(B.UV0,0);
			const auto Station=A.DistanceToStation(FTrackDistance(Distance));
			if (!Station.IsOk()) continue;
			const auto F=A.EvaluateTrackFrame(Station.Value).Value;
			const auto Mid=B.Origin+(Vec(B.Positions,P)+Vec(B.Positions,Q))*.5;
			if (B.UV0[P*2]==B.UV1[P*2] && B.UV0[P*2+1]==B.UV1[P*2+1]) continue; // planar cap UVs
			const double U=Average(B.UV1,0), V=Average(B.UV1,1);
			const double C=std::cos(Rail.Inclination), S=std::sin(Rail.Inclination);
			const double W=std::copysign(Rail.OriginLateral+C*U-S*V,Dot(Mid-F.Origin,F.Basis.R));
			const auto Exact=F.Origin+F.Basis.R*W+F.Basis.U*(S*U+C*V);
			Worst=std::max(Worst,Length(Exact-Mid));
		}
}

void CheckCustomRails(const FTrackAlignment& A, bool Thorough)
{
	FRenderReport Report;
	FCompiledTrackVisual V;
	REQUIRE(DeriveGaugeParams(A,V.Gauge)==Status::Ok);
	std::vector<FChunkRange> Ranges;
	REQUIRE(PartitionAlignment(A,{},Ranges,Report)==Status::Ok);
	{
		auto TwoLevels=SynthPrism(2.f,1,5);
		TwoLevels.Lods.push_back(SynthPrism(2.f,1,2).Lods.front());
		FCompiledRailMesh Checked;
		FRenderReport CheckReport;
		REQUIRE(CompileRailMesh(TwoLevels,{},V.Gauge,Checked,CheckReport)==Status::Ok);
		for (auto& P : TwoLevels.Lods[1].Positions)
			if (P[2]<-.08f) P[1]+=.02f;
		REQUIRE(CompileRailMesh(TwoLevels,{},V.Gauge,Checked,CheckReport)!=Status::Ok);
		REQUIRE(CheckReport.Issues.back().Code==ERenderIssueCode::LodDeviationExceeded);
	}
	for (int Run=0;Run<(Thorough?5:1);++Run)
	{
		auto Desc=SynthPrism(Run==1?.6f:Run==2?1.1f:Run==3?10.f:1.f,Run==3?0:1,Run==4?5:2);
		Desc.PhaseOffset=Run==2?.21:Run==4?5e-8:0.;
		Desc.UvMode=Run==2?ERailMeshUv::TrackDistance:ERailMeshUv::Imported;
		Desc.Repeat=Run==3?ERailMeshRepeat::StretchToFit:ERailMeshRepeat::ExactClip;
		REQUIRE(CompileRailMesh(Desc,{std::atan(.025)},V.Gauge,V.RailMesh.emplace(),Report)==Status::Ok);
		FCompiledRail Profile;
		REQUIRE(CompileRailProfile(SyntheticRailA(),{std::atan(.025)},V.Gauge,{.001,.004},Profile,Report)==Status::Ok);
		REQUIRE(std::abs(V.RailMesh->OriginLateral-Profile.OriginLateral)<1e-8);
		if (!Run)
		{
			auto WithBed=V;
			REQUIRE(CompileTrackbed(SyntheticBedA(),V.RailMesh->SeatDepth,.15,WithBed.Trackbed.emplace(),Report)==Status::Ok);
			WithBed.TrackbedMaterialBase=2;
			FRenderMeshBuffers Mesh;
			FSamplingStats Sampling;
			REQUIRE(BuildChunkMesh(A,WithBed,{&Ranges.front(),0,true,true},Mesh,Sampling,Report)==Status::Ok);
			REQUIRE(Mesh.Sections.back().MaterialSlot==2 && Mesh.UV3.size()==2*Mesh.VertexCount());
			REQUIRE(Mesh.Colors.size()==4*Mesh.VertexCount() && Mesh.Colors.back()==255 && Mesh.UV3.back()==0);
		}
		auto Build=[&](size_t I){
			FRenderMeshBuffers Buffer;
			FRenderReport Errors;
			FSamplingStats Stats;
			REQUIRE(BuildChunkMesh(A,V,{&Ranges[I],0,true,false},Buffer,Stats,Errors)==Status::Ok);
			for (auto& E:Errors.Issues) REQUIRE(E.Code!=ERenderIssueCode::CapUnavailable);
			REQUIRE(!Errors.HasErrors());
			return Buffer;
		};
		std::vector<FRenderMeshBuffers> Baseline;
		for (size_t I=0;I<Ranges.size();++I)
		{
			auto& B=Baseline.emplace_back(Build(I));
			REQUIRE(B.UV3.size()==2*B.VertexCount() && B.Colors.size()==4*B.VertexCount());
			REQUIRE(B.Sections.size()==Desc.Lods[0].Sections.size());
			for (size_t J=0;J<B.VertexCount();++J)
			{
				auto N=Vec(B.Normals,J), T=Vec(B.Tangents,J);
				REQUIRE(std::abs(Length(N)-1)<1e-6 && std::abs(Length(T)-1)<1e-6 && std::abs(Dot(N,T))<1e-6);
				REQUIRE(std::abs(B.BinormalSigns[J])==1.f && B.UV3[2*J+1]==.75f);
			}
			for (size_t J=0;J<B.Indices.size();J+=3)
			{
				auto Id=B.Indices[J], Y=B.Indices[J+1], Z=B.Indices[J+2];
				auto P=Vec(B.Positions,Id);
				auto Area=Cross(Vec(B.Positions,Z)-P,Vec(B.Positions,Y)-P);
				REQUIRE(Dot(Normalize(Area),Vec(B.Normals,Id))>.5);
			}
		}
		CheckTube(Baseline);
		if (!Run && Thorough)
		{
			double Worst=0;
			for (size_t I=0;I<Ranges.size();++I)
				CheckCustomChord(A,*V.RailMesh,Baseline[I],std::floor(Ranges[I].D0.Value),Worst);
			std::printf("SYNTH-R60 custom edge midpoint error %.12g m\n",Worst);
			REQUIRE(Worst<=.001);
		}
		if (!Run && Thorough)
		{
			std::vector<std::thread> Workers;
			for (size_t I=0;I<8;++I)
				Workers.emplace_back([&,I](){
					auto J=I%Ranges.size();
					auto B=Build(J);
					auto& Ref=Baseline[J];
					REQUIRE(B.Positions==Ref.Positions && B.Indices==Ref.Indices && B.Normals==Ref.Normals &&
							B.Tangents==Ref.Tangents && B.Colors==Ref.Colors && B.UV0==Ref.UV0);
				});
			for (auto& Worker:Workers) Worker.join();
		}
	}
}

void CheckRailJacobian()
{
	using namespace Railway::Rendering::RailDeform;
	// These radii exceed the RailwayTrack curvature limit. Use exact circular
	// derivatives as inputs to the production admissibility predicate.
	REQUIRE(CheckStretch(1-.55/.45,.5)==ERenderIssueCode::InvertedDeformation);
	REQUIRE(CheckStretch(1-.55/.9,.5)==ERenderIssueCode::DeformationNearSingular);
	REQUIRE(!CheckStretch(1-.55/60,.5));
	double Worst=0;
	for (auto Pivot : {ECantPivot::Centerline,ECantPivot::LowRail})
	{
		FTrackBuildReport R;
		auto A=FTrackAlignmentBuilder::Build(Synth(1,0,Pivot),{},R);
		REQUIRE(A);
		for (double Side : {-1.,1.})
			for (double S : {44.,56.,86.,132.,146.,175.,189.,245.,255.})
			{
				const FStation Station(S);
				const auto F=A->EvaluateTrackFrame(Station).Value;
				const auto B=F.Basis;
				const auto Omega=A->EvaluateFrameRates(Station).Value.AngularVelocity;
				const auto D=F.Distance.Value;
				constexpr double H=1.e-4, U=.021, Z=-.01, Taper=.04;
				auto Map=[&](double X,double V) {
					const auto At=A->DistanceToStation(FTrackDistance(D+X));
					REQUIRE(At.IsOk());
					const auto Q=A->EvaluateTrackFrame(At.Value).Value;
					return Q.Origin+Q.Basis.R*(Side*(.525+U+Taper*X))+Q.Basis.U*(Z+V);
				};
				const auto Along=(Map(H,0)-Map(-H,0))*(.5/H);
				const auto Up=(Map(0,H)-Map(0,-H))*(.5/H);
				const auto Reference=Normalize(Cross(Up,Along))*Side;
				const auto Centre=(A->EvaluateTrackFrame(FStation(S+H)).Value.Origin-
					A->EvaluateTrackFrame(FStation(S-H)).Value.Origin)*(.5/H);
				const auto J=(Centre+Cross(Omega,B.R*(Side*(.525+U))+B.U*Z))*(1/std::hypot(1.,F.Grade));
				const auto Normal=TransformNormal({-Taper,1,0},B.T,J,B.R*Side,B.U,ERailMeshNormals::Jacobian);
				Worst=std::max(Worst,std::atan2(Length(Cross(Reference,Normal)),Dot(Reference,Normal))*180/std::numbers::pi);
			}
	}
	std::printf("SYNTH tapered normal, central differences %.12g degrees\n",Worst);
	REQUIRE(Worst<=1e-4);
}

void TestCustomRails()
{
	CheckRailJacobian();
	FTrackBuildReport R;
	auto A=FTrackAlignmentBuilder::Build(Synth(1,0,ECantPivot::LowRail),{},R);
	REQUIRE(A);
	CheckCustomRails(*A,true);
	auto Far=FTrackAlignmentBuilder::Build(Synth(1.435,500000,ECantPivot::Centerline),{},R);
	REQUIRE(Far);
	CheckCustomRails(*Far,false);
	FRenderReport Report;
	FCompiledTrackVisual V;
	REQUIRE(DeriveGaugeParams(*A,V.Gauge)==Status::Ok);
	std::vector<FChunkRange> Chunks;
	REQUIRE(PartitionAlignment(*A,{},Chunks,Report)==Status::Ok);
	for (int Case=0;Case<7;++Case)
	{
		auto Desc=SynthPrism(1);
		auto& D=Desc.Lods[0];
		switch(Case)
		{
		case 0:D.Indices[0]=10000;break;
		case 1:D.Positions[0][1]=NAN;break;
		case 2:Desc.SegmentLength=2;break;
		case 3:D.Positions[0][1]+=.001f;break;
		case 4:D.Normals.clear();break;
		case 5:D.Sections[1].FirstIndex=0;break;
		case 6:D.Positions.resize(65537);break;
		}
		FRenderReport Errors;
		FCompiledRailMesh Bad;
		REQUIRE(CompileRailMesh(Desc,{},V.Gauge,Bad,Errors)==Status::RailMeshInvalid && Errors.HasErrors());
	}
	auto& Rail=V.RailMesh.emplace();
	REQUIRE(CompileRailMesh(SynthPrism(1),{},V.Gauge,Rail,Report)==Status::Ok);
	const auto Digest=HashChunk(Chunks.front(),V,0);
	auto Changed=[&](auto Edit){
		auto Copy=V;
		Edit(Copy.RailMesh->Mesh);
		REQUIRE(HashChunk(Chunks.front(),Copy,0)!=Digest);
	};
	Changed([](auto& M){++M.SourceHash;});
	Changed([](auto& M){M.TrackDistanceTile+=.1;});
	Changed([](auto& M){M.UvMode=ERailMeshUv::TrackDistance;});
	Changed([](auto& M){++M.UvSpanTiles;});
	Changed([](auto& M){M.NormalMode=ERailMeshNormals::FrameRotation;});
	Changed([](auto& M){M.Repeat=ERailMeshRepeat::StretchToFit;});
	Changed([](auto& M){M.PhaseOffset=.1;});
	Changed([](auto& M){M.GaugeSlice=.1;});
	Changed([](auto& M){M.bGaugeExplicit=true;});
	Changed([](auto& M){M.GaugeFaceLateral=-.025;});
	Changed([](auto& M){M.MinStretch=.3;});
	Changed([](auto& M){M.MaxStretchRatio=1.6;});
	Changed([](auto& M){M.MaxStretch=.1;});
	FRailMeshRepeatPlan Plan;
	const auto Distance=A->GetLength3D().Value;
	REQUIRE(PlanRailMeshRepeat(Rail,0,Distance,Plan,Report)==Status::Ok && Plan.First==0 && Plan.Last==290);
	std::mt19937 Random(4004);
	for (int Trial=0;Trial<1000;++Trial)
	{
		const auto Split=std::uniform_real_distribution<double>(0,Distance)(Random);
		const auto K=std::int64_t(std::floor((Split-Plan.Anchor)/Plan.EffectiveLength));
		REQUIRE(Plan.Boundary(K)<=Split && Plan.Boundary(K+1)>Split);
	}
	Rail.Mesh.Repeat=ERailMeshRepeat::StretchToFit;
	REQUIRE(PlanRailMeshRepeat(Rail,0,Distance,Plan,Report)==Status::Ok && Plan.Last==289 && Plan.Boundary(290)==Distance);
	Rail.Mesh.SegmentLength=7;
	REQUIRE(PlanRailMeshRepeat(Rail,0,10,Plan,Report)==Status::RailMeshInvalid);
	REQUIRE(Report.Issues.back().Code==ERenderIssueCode::SegmentStretchExceeded);
	Report={};
	for (int Tier=-1;Tier<4;++Tier)
	{
		V.RailMesh.reset();
		V.Rail.reset();
		if (Tier<0)
			REQUIRE(CompileRailProfile(SyntheticRailA(),{},V.Gauge,{.001,.004},V.Rail.emplace(),Report)==Status::Ok);
		else
			REQUIRE(CompileRailMesh(SynthPrism(Tier==3?12.f:Tier==2?3.f:1.f,Tier,Tier==3?50:Tier==2?10:2),
				{},V.Gauge,V.RailMesh.emplace(),Report)==Status::Ok);
		FRenderMeshBuffers B;
		FSamplingStats Stats;
		using Clock=std::chrono::steady_clock;
		auto Start=Clock::now();
		REQUIRE(BuildChunkMesh(*A,V,{&Chunks.front(),0,true,false},B,Stats,Report)==Status::Ok);
		auto Ms=std::chrono::duration<double,std::milli>(Clock::now()-Start).count();
		const auto Bytes=4*(B.Positions.size()+B.Normals.size()+B.Tangents.size()+B.BinormalSigns.size()+
			B.UV0.size()+B.UV1.size()+B.LocalDistance.size()+B.UV3.size()+B.Indices.size())+B.Colors.size()+sizeof(FMeshSection)*B.Sections.size();
		const char* Names[]={"Procedural","M-LOW","M-MED","M-HIGH","M-STRESS"};
		std::printf("SYNTH-R60 1 chunk %.3fm %s %.3f ms %u vertices %zu triangles %zu payload bytes\n",
			Chunks.front().S1.Value,Names[Tier+1],Ms,B.VertexCount(),B.Indices.size()/3,Bytes);
	}
	std::puts("Custom rails: descriptor, repetition, attributes, winding, parallel regeneration and budget checks passed");
}
}
