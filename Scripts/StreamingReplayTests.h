#pragma once
#include <cstring>

namespace
{
// RR-S-DET-01 and RR-S-CM-DET-01. Compare bytes directly, excluding struct padding.
// Full reference through 1 km, sparse windows on longer routes to bound live storage.
void TestStreamingReplay()
{
	for (int Metres : {100,1000,10000,50000,100000})
	{
		FTrackBuildReport TrackReport;
		auto A=FTrackAlignmentBuilder::Build(BenchmarkRoute(Metres),{},TrackReport);
		REQUIRE(A);
		for (bool Imported : {false,true})
		{
			FCompiledTrackVisual V;
			FRenderReport Report;
			REQUIRE(DeriveGaugeParams(*A,V.Gauge)==Status::Ok);
			if (Imported)
				REQUIRE(CompileRailMesh(SynthPrism(1.f,1,2),{},V.Gauge,V.RailMesh.emplace(),Report)==Status::Ok);
			else
				REQUIRE(CompileRailProfile(SyntheticRailA(),{},V.Gauge,{.001,.004},V.Rail.emplace(),Report)==Status::Ok);
			auto& Sleepers=V.Sleepers.emplace();
			Sleepers.Variants.resize(2);
			Sleepers.Variants.back().AssetSlot=1;
			Sleepers.Spacing=.65;
			V.Fasteners.emplace_back().SeatOffsets={{.08,.01},{-.08,.01}};
			std::vector<FChunkRange> C;
			REQUIRE(PartitionVisualAlignment(*A,V,C,Report)==Status::Ok && !C.empty());
			auto Generate=[&](size_t I){
				FRenderReport Local;
				FRenderMeshBuffers M;
				FSamplingStats Stats;
				REQUIRE(BuildChunkMesh(*A,V,{&C[I],0,true,false},M,Stats,Local)==Status::Ok && !Local.HasErrors());
				std::vector<FRenderInstance> S,F;
				REQUIRE(PlaceSleepers(*A,V,C[I],S,Local)==Status::Ok);
				REQUIRE(PlaceFasteners(V,S,F,Local)==Status::Ok);
				std::vector<unsigned char> Bytes;
				auto Append=[&](const auto& Value){
					const auto* P=reinterpret_cast<const unsigned char*>(&Value);
					Bytes.insert(Bytes.end(),P,P+sizeof Value);
				};
				auto Vector=[&](const auto& Values){
					Append(Values.size());
					if (!Values.empty())
					{
						const auto* P=reinterpret_cast<const unsigned char*>(Values.data());
						Bytes.insert(Bytes.end(),P,P+Values.size()*sizeof(Values.front()));
					}
				};
				auto XYZ=[&](FTrackVec3 P){ Append(P.X); Append(P.Y); Append(P.Z); };
				XYZ(M.Origin);
				Vector(M.Positions); Vector(M.Normals); Vector(M.Tangents); Vector(M.BinormalSigns);
				Vector(M.UV0); Vector(M.UV1); Vector(M.LocalDistance); Vector(M.UV3); Vector(M.Colors); Vector(M.Indices);
				Append(M.Sections.size());
				for (const auto& Sec:M.Sections) { Append(Sec.FirstIndex); Append(Sec.IndexCount); Append(Sec.MaterialSlot); }
				for (auto* List:{&S,&F})
				{
					Append(List->size());
					for (const auto& B:*List)
					{
						XYZ(B.Position); XYZ(B.Basis.T); XYZ(B.Basis.R); XYZ(B.Basis.U);
						Append(B.AssetSlot); Append(B.GridIndex); Append(B.Rail);
					}
				}
				return Bytes;
			};
			const size_t N=C.size();
			std::vector<size_t> Order;
			for (size_t I=0;I<N;++I)
				if (Metres<=1000 || I<3 || I+3>=N || (I+1>=N/2 && I<=N/2+1)) Order.push_back(I);
			std::vector<std::vector<unsigned char>> Reference(N);
			for (auto I:Order) Reference[I]=Generate(I);
			{
				std::vector<std::jthread> Jobs;
				for (size_t J=0;J<8;++J)
					Jobs.emplace_back([&,J]{
						for (size_t K=J;K<Order.size();K+=8)
						{
							const auto I=Order[Order.size()-1-K];
							REQUIRE(Generate(I)==Reference[I]);
						}
						const auto I=Order[J%Order.size()];
						REQUIRE(Generate(I)==Reference[I]);
					});
			}
			REQUIRE(Generate(N/2)==Reference[N/2]);
			std::printf("Replay %d m %s: %zu/%zu chunks passed\n",Metres,Imported?"M-MED":"profile",Order.size(),N);
		}
	}
}
}
