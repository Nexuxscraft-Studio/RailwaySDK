#pragma once
#include "RenderGeometry/ProfileImport.h"
#include <cassert>

inline void TestProfileImport()
{
	using namespace Railway::Rendering;
	FRailProfileDesc A, B;
	FRenderReport R;
	const char* Csv = "\xef\xbb\xbf# railway-rail-profile v1\r\n# test\nlod,u_m,v_m,edge,region\n0,0.05,-0.1,hard,0\n0,0,0,soft,0\n0,-0.05,-0.1,hard,0\n";
	std::string Json = R"({"format":"railway-rail-profile","version":1,"units":"m",
		"provenance":{"synthetic":true,"source":"","license":"","validity":"","notes":""},
		"regions":["Region0"],"lods":[{"maxDeviation_m":0,"outline":[
			{"u":0.05,"v":-0.1,"edge":"hard","region":0},
			{"u":0,"v":0,"edge":"soft","region":0},
			{"u":-0.05,"v":-0.1,"edge":"hard","region":0}]}]})";
	assert(ParseRailProfileCsv(Csv,A,R)==ERenderStatus::Ok);
	assert(ParseRailProfileJson(Json,B,R)==ERenderStatus::Ok);
	assert(A.Regions==B.Regions && A.LodMaxDeviation==B.LodMaxDeviation && A.bSynthetic && B.bSynthetic);
	assert(A.Lods[0].size()==3 && B.Lods[0].size()==3);
	for (size_t I=0; I<3; ++I)
	{
		auto X=A.Lods[0][I], Y=B.Lods[0][I];
		assert(X.U==Y.U && X.V==Y.V && X.Region==Y.Region && X.Edge==Y.Edge);
	}
	assert(ParseRailProfileCsv("lod,u_m,v_m,edge,region\n0,nan,0,hard,0",A,R)!=ERenderStatus::Ok);
	assert(R.Issues.back().Value==2 && A.Lods[0].size()==3);
	assert(ParseRailProfileJson(Json+"!",B,R)!=ERenderStatus::Ok);
	Json.replace(Json.find("\"m\""),3,"\"mm\"");
	assert(ParseRailProfileJson(Json,B,R)!=ERenderStatus::Ok);
	Json[Json.find(":1")+1]='2';
	assert(ParseRailProfileJson(Json,B,R)!=ERenderStatus::Ok);
	assert(R.Issues.back().Code==ERenderIssueCode::UnsupportedFormatVersion);
}
