#pragma once
#include <numeric>

namespace
{
FTrackAlignmentDesc BenchmarkRoute(int Metres)
{
	using T = EHorizontalElementType;
	const double L=Metres;
	FTrackAlignmentDesc D;
	D.Id="SYNTH_B"+std::to_string(Metres);
	D.GaugeParams={1,1.05,.014};
	double X=0;
	auto Add=[&](double Length,double A=0.,double B=0.) {
		D.Horizontal.push_back({{1,std::uint32_t(D.Horizontal.size()+1)},
			A!=B?T::Clothoid:A==0?T::Straight:T::Arc,Length,A,B,{},0});
		X+=Length;
	};
	std::mt19937_64 R(4000+Metres/1000);
	auto Draw=[&](double A,double B){return A+(B-A)*double(R()>>11)*0x1p-53;};
	if (Metres==100)
	{
		Add(30); Add(20,0,1./60); Add(30,1./60,1./60); Add(20,1./60,0);
		D.Profile={{0,0,0},{100,2,0}};
		D.Cant={{0,0},{30,0},{50,.04},{80,.04},{100,0}};
	}
	else if (Metres==1000)
	{
		Add(200); Add(100,0,.0025); Add(400,.0025,.0025); Add(100,.0025,0); Add(200);
		D.Profile={{0,0,0},{300,6,100},{700,-2,100},{1000,4,0}};
		D.Cant={{0,0},{L,0}};
	}
	else
	{
		double Sign=1;
		D.Cant={{0,0}};
		while (L-X>900)
		{
			Add(Draw(150,400)); D.Cant.push_back({X,0});
			const double K=Sign/Draw(80,600), Cant=Sign*Draw(0,.08);
			Add(Draw(30,80),0,K); D.Cant.push_back({X,Cant});
			Add(Draw(80,300),K,K); D.Cant.push_back({X,Cant});
			Add(Draw(30,80),K,0); D.Cant.push_back({X,0});
			Sign=-Sign;
		}
		Add(L-X); D.Cant.push_back({L,0});
		double S=0,Z=0;
		D.Profile={{0,0,0}};
		while (L-S>900)
		{
			const double Step=Draw(300,800);
			S+=Step; Z+=Step*Draw(-.03,.03);
			D.Profile.push_back({S,Z,100});
		}
		D.Profile.push_back({L,Z,0});
	}
	return D;
}

void BenchmarkNetwork()
{
	using Clock=std::chrono::steady_clock;
	std::puts("route_m,tier,chunks,failures,vertices,triangles,buffer_bytes,wall_ms,mean_ms,median_ms,p95_ms,max_ms,warnings");
	for (int Length : {100,1000,10000,50000,100000})
	{
		FTrackBuildReport R;
		auto A=FTrackAlignmentBuilder::Build(BenchmarkRoute(Length),{},R);
		REQUIRE(A);
		for (int Tier=-1;Tier<=3;++Tier)
		{
			FCompiledTrackVisual V;
			FRenderReport Report;
			REQUIRE(DeriveGaugeParams(*A,V.Gauge)==Status::Ok);
			if (Tier<0)
				REQUIRE(CompileRailProfile(SyntheticRailA(),{},V.Gauge,{.001,.004},V.Rail.emplace(),Report)==Status::Ok);
			else
				REQUIRE(CompileRailMesh(SynthPrism(Tier==3?12.f:Tier==2?3.f:1.f,Tier,Tier==3?50:Tier==2?10:2),
					{},V.Gauge,V.RailMesh.emplace(),Report)==Status::Ok);
			std::vector<FChunkRange> Chunks;
			const auto Start=Clock::now();
			const auto Partition=PartitionVisualAlignment(*A,V,Chunks,Report);
			REQUIRE(Partition==Status::Ok || Partition==Status::BudgetExceeded);
			std::atomic<size_t> Next{},Vertices{},Triangles{},Bytes{},Failures{},Warnings{};
			for (const auto& Issue:Report.Issues) if (Issue.Severity==ERenderIssueSeverity::Error) ++Failures;
			const char* Names[]={"Procedural","M-LOW","M-MED","M-HIGH","M-STRESS"};
			if (Chunks.empty())
			{
				std::printf("%d,%s,0,%zu,0,0,0,,,,,,0\n",Length,Names[Tier+1],Failures.load());
				continue;
			}
			std::vector<double> Times(Chunks.size());
			std::vector<std::thread> Workers;
			for (int W=0;W<8;++W)
				Workers.emplace_back([&]{
					for (;;)
					{
						const size_t I=Next++;
						if (I>=Chunks.size()) break;
						FRenderMeshBuffers B;
						FSamplingStats Stats;
						FRenderReport Local;
						auto T=Clock::now();
						auto Result=BuildChunkMesh(*A,V,{&Chunks[I],0,true,false},B,Stats,Local);
						Times[I]=std::chrono::duration<double,std::milli>(Clock::now()-T).count();
						if (Result!=Status::Ok || Local.HasErrors())
						{
							if (++Failures==1 && !Local.Issues.empty())
							{
								const auto& E=Local.Issues.back();
								std::fprintf(stderr,"First failure %d/%d: %s station %.12g code %d\n",Length,Tier,E.Field.c_str(),E.Station,int(E.Code));
							}
						}
						for (const auto& Issue:Local.Issues) if(Issue.Severity==ERenderIssueSeverity::Warning) ++Warnings;
						Vertices+=B.VertexCount(); Triangles+=B.Indices.size()/3;
						Bytes+=4*(B.Positions.size()+B.Normals.size()+B.Tangents.size()+B.BinormalSigns.size()+
							B.UV0.size()+B.UV1.size()+B.LocalDistance.size()+B.UV3.size()+B.Indices.size())+B.Colors.size()+sizeof(FMeshSection)*B.Sections.size();
					}
				});
			for (auto& W:Workers) W.join();
			auto Ms=std::chrono::duration<double,std::milli>(Clock::now()-Start).count();
			std::sort(Times.begin(),Times.end());
			const auto N=Times.size();
			std::printf("%d,%s,%zu,%zu,%zu,%zu,%zu,%.3f,%.3f,%.3f,%.3f,%.3f,%zu\n",Length,Names[Tier+1],N,Failures.load(),
				Vertices.load(),Triangles.load(),Bytes.load(),Ms,std::accumulate(Times.begin(),Times.end(),0.)/double(N),
				(Times[N/2]+Times[(N-1)/2])/2,Times[(95*N-1)/100],Times.back(),Warnings.load());
			std::fflush(stdout);
		}
	}
}
}
