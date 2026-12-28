#include "RenderGeometry/RailBox.h"
#include "RenderGeometry/Extrusion.h"
#include "TrackCore/TrackAlignmentBuilder.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace
{
using namespace Railway::Track;
using namespace Railway::Rendering;
using Status = ERenderStatus;
#define REQUIRE(expr) do { if (!(expr)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); std::exit(1); } } while (false)

FTrackAlignmentDesc Synth(double G, double X, ECantPivot Pivot)
{
	using T = EHorizontalElementType;
	constexpr double K = 1.0/60;
	FTrackAlignmentDesc D;
	D.Id = "SYNTH-R60";
	D.StartPosition = {X,0};
	D.GaugeParams = {G,G+.05,.014};
	D.CantPivot = Pivot;
	D.Horizontal = {{{1,1},T::Straight,40,0,0,{},0},{{1,2},T::Clothoid,30,0,K,{},0},
		{{1,3},T::Arc,50,K,K,{},0},{{1,4},T::Clothoid,30,K,0,{},0},{{1,5},T::Straight,20,0,0,{},0},
		{{1,6},T::Clothoid,25,0,-K/2,{},0},{{1,7},T::Arc,40,-K/2,-K/2,{},0},
		{{1,8},T::Clothoid,25,-K/2,0,{},0},{{1,9},T::Straight,30,0,0,{},0}};
	D.Profile = {{0,10,0},{120,13,80},{290,10.45,0}};
	D.Cant = {{0,0},{40,0},{70,.055},{120,.055},{150,0},{170,0},{195,-.0275},{235,-.0275},{260,0},{290,0}};
	return D;
}

void Sample(const FTrackAlignment& A, bool Jump, bool Reference)
{
	const FCrossSectionPoint Points[] = {{-2,0,EAnchor::Track},{2,0,EAnchor::Track},
		{-2,-.5,EAnchor::Track},{2,-.5,EAnchor::Track}};
	FLodTolerance T;
	T.FrameAngle = std::numbers::pi / 180;
	FSamplingStats Stats;
	FRenderReport Report;
	std::vector<FStation> S;
	auto Run = [&](double Start = 0.) {
		return SampleRenderStations(A,FStation(Start),FStation(290),Points,T,S,Stats,Report);
	};
	REQUIRE(Run()==Status::Ok && !Stats.ToleranceNotMet);
	auto Has = [&](double B) { return std::any_of(S.begin(),S.end(),[B](auto V){ return V.Value==B; }); };
	for (double B : {0,40,70,120,150,170,195,235,260,290}) REQUIRE(Has(B));
	if (!Jump) REQUIRE(Has(80) && Has(160));
	double Worst = 0;
	auto Get = [&](double V, ETrackSide Side = ETrackSide::After) {
		const auto F = A.EvaluateTrackFrame(FStation(V),Side);
		REQUIRE(F.IsOk());
		return F.Value;
	};
	for (size_t I=1; I<S.size(); ++I)
	{
		const double L=S[I-1].Value, R=S[I].Value;
		REQUIRE(R>L && R-L<=8);
		auto F=Get(L), H=Get(R,ETrackSide::Before);
		for (int J=1; J<16; ++J)
		{
			double U=J/16.;
			auto M=Get(L+(R-L)*U);
			for (auto P : Points)
			{
				auto At=[P](const FTrackFrame& V){ return V.Origin+V.Basis.R*P.W+V.Basis.U*P.Z; };
				Worst=std::max(Worst,Length(At(M)-(At(F)*(1-U)+At(H)*U)));
			}
		}
	}
	std::printf("RR-S-SAMPLE-%02d: %zu stations, dense max %.12g m\n",Jump?2:1,S.size(),Worst);
	REQUIRE(Worst<=T.ChordError);
	if (Reference)
	{
		// Independent rendering_reference.py sample_range / dense_error, same four points.
		REQUIRE(std::abs(A.GetLength3D().Value-290.045953)<5e-7);
		REQUIRE(S.size()==273 && std::abs(Worst-.0009899693529623803)<1e-9);
	}
	const auto First=S;
	REQUIRE(Run()==Status::Ok && S.size()==First.size());
	for (size_t I=0; I<S.size(); ++I) REQUIRE(S[I].Value==First[I].Value);
	T.FrameAngle=1e-8;
	T.MaxDepth=0;
	REQUIRE(Run()==Status::Ok && Stats.ToleranceNotMet>0 && !S.empty());
	REQUIRE(std::any_of(Report.Issues.begin(),Report.Issues.end(),[](auto& I){
		return I.Code==ERenderIssueCode::ToleranceNotMet && I.Severity==ERenderIssueSeverity::Warning;
	}));
	REQUIRE(Run(291)==Status::InvalidInput && S.empty());
	T.MinSpacing=9;
	REQUIRE(Run()==Status::InvalidInput && S.empty());
	T.MinSpacing=.05;
	for (double E : {0.,-1.,std::numeric_limits<double>::quiet_NaN()})
	{
		T.ChordError=E;
		REQUIRE(Run()==Status::InvalidInput && S.empty());
	}
}

void Mesh(const FTrackAlignment& A, double G, double X)
{
	FGaugeParams Gauge;
	for (double V : {0,90,215,290})
	{
		REQUIRE(DeriveGaugeParams(A,Gauge,FStation(V))==Status::Ok);
		double C=std::max(1.,std::abs(A.EvaluateTrackFrame(FStation(V)).Value.Origin.X));
		double Tol=1e-9+8*(std::nextafter(C,INFINITY)-C);
		REQUIRE(std::abs(Gauge.Gauge-G)<=Tol && std::abs(Gauge.MeasurementDepth-.014)<=Tol);
		REQUIRE(std::abs(Gauge.CantReferenceWidth-(G+.05))<=Tol);
	}
	FRenderReport Report;
	std::vector<FChunkRange> Chunks;
	REQUIRE(PartitionAlignment(A,{},Chunks,Report)==Status::Ok && Chunks.size()==2);
	FCompiledTrackVisual Visual;
	Visual.Gauge={G,.014,G+.05};
	FRenderMeshBuffers M;
	FSamplingStats Stats;
	auto Build=[&](){ return BuildChunkMesh(A,Visual,{&Chunks.front(),0,true,false},M,Stats,Report); };
	REQUIRE(Build()==Status::Ok && !M.Indices.empty() && M.Indices.size()%3==0);
	REQUIRE(M.Normals.size()==M.Positions.size());
	auto Vec=[&](const auto& Buffer, size_t I){
		REQUIRE(I<M.VertexCount());
		return FTrackVec3{Buffer[3*I],Buffer[3*I+1],Buffer[3*I+2]};
	};
	for (size_t I=0; I<M.Indices.size(); I+=3)
	{
		auto Id=M.Indices[I];
		auto P=Vec(M.Positions,Id);
		auto N=Cross(Vec(M.Positions,M.Indices[I+2])-P,Vec(M.Positions,M.Indices[I+1])-P);
		REQUIRE(Dot(N,Vec(M.Normals,Id))>0);
	}
	if (!X)
	{
		// Check the first ring in local coordinates and both cant signs at exact breakpoints.
		for (double V : {0,70,195})
		{
			auto F=A.EvaluateTrackFrame(FStation(V)).Value;
			for (double Side : {-1.,1.})
			{
				auto Face=RailBoxPosition(F,Side*G*.5,-.014);
				const auto Ref=A.EvaluateRail(FStation(V),Side<0 ? ERailSide::Left : ERailSide::Right,ERailReference::GaugePoint);
				REQUIRE(Ref.IsOk() && Length(Ref.Value-Face)<=1e-9);
				auto Target=F.Origin+F.Basis.R*(Side*G*.5)-M.Origin;
				double Best=1e9;
				for (size_t I=0; I<M.VertexCount(); ++I)
					Best=std::min(Best,Length(Vec(M.Positions,I)-Target));
				REQUIRE(Best<=std::max(1e-9,Length(Target)*std::numeric_limits<float>::epsilon()));
			}
		}
	}
	Visual.Gauge.Gauge+=.01;
	REQUIRE(Build()!=Status::Ok);
	REQUIRE(std::any_of(Report.Issues.begin(),Report.Issues.end(),[](auto& I){return I.Code==ERenderIssueCode::GaugeSourceMismatch;}));
}
}

#include "ProfileImportTests.h"
#include "RailProfileTests.h"
#include "ProductionRailTests.h"
#include "CustomRailTests.h"
#include "RenderNetworkBenchmark.h"
#include "PlacementTests.h"
#include "StreamingReplayTests.h"
#include "ConstructionTests.h"
int main(int argc, char** argv)
{
	if (argc==2 && std::string(argv[1])=="--network") { BenchmarkNetwork(); return 0; }
	TestConstructions();
	TestStreamingReplay();
	TestProfileImport();
	TestRailProfile();
	TestProductionRails();
	TestCustomRails();
	FTrackBuildReport R;
	for (double G : {.75,1.,1.435,1.668})
		for (double X : {0.,9.9e6})
			for (auto Pivot : {ECantPivot::Centerline,ECantPivot::LowRail})
			{
				auto A=FTrackAlignmentBuilder::Build(Synth(G,X,Pivot),{},R);
				REQUIRE(A);
				Mesh(*A,G,X);
				if (!X && Pivot==ECantPivot::Centerline) TestPlacement(*A,G);
				if (G==1 && !X && Pivot==ECantPivot::Centerline) Sample(*A,false,true);
			}
	auto D=Synth(1,0,ECantPivot::Centerline);
	{
		auto Narrow=D;
		Narrow.GaugeParams={1,1+5e-10,.014};
		auto A=FTrackAlignmentBuilder::Build(Narrow,{},R);
		REQUIRE(A);
		FRenderReport Report;
		std::vector<FChunkRange> Chunks;
		REQUIRE(PartitionAlignment(*A,{},Chunks,Report)==Status::Ok);
		FRenderMeshBuffers M;
		FSamplingStats Stats;
		REQUIRE(BuildChunkMesh(*A,{}, {&Chunks.front(),0,true,false},M,Stats,Report)==Status::Ok);
		REQUIRE(Report.HasErrors() && !M.Indices.empty() && Report.Issues.back().Code==ERenderIssueCode::RailWidthMismatch);
	}
	D.Profile={{0,10,0},{120,7,80},{290,9.55,0}};
	auto Sag=FTrackAlignmentBuilder::Build(D,{},R);
	REQUIRE(Sag);
	Sample(*Sag,false,false);
	D.Horizontal={{{1,1},EHorizontalElementType::Straight,70,0,0,{},0},
		{{1,2},EHorizontalElementType::Arc,220,1./60,1./60,{},0}};
	D.Profile={{0,10,0},{120,10,0},{290,11,0}};
	FTrackValidationPolicy Policy;
	Policy.MaxGradeBreak=.01;
	auto Jump=FTrackAlignmentBuilder::Build(D,Policy,R);
	REQUIRE(Jump);
	Sample(*Jump,true,false);
	CheckProductionMesh(*Jump,false);
	CheckCustomRails(*Jump, false);
	std::puts("RR-S-GAUGE-01, RR-S-PLACE-01, RR-S-SAMPLE-01/02/03 passed");
}
