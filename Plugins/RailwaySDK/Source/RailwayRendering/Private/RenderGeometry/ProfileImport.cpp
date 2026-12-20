#include "RenderGeometry/ProfileImport.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>

namespace Railway::Rendering
{
namespace
{
using View = std::string_view;

bool ValidUtf8(View Text)
{
	while (!Text.empty())
	{
		unsigned char C = Text.front();
		Text.remove_prefix(1);
		if (!C) return false;
		if (C < 128) continue;
		if (C < 194 || C > 244) return false;
		int N = C < 224 ? 1 : C < 240 ? 2 : 3;
		unsigned Code = C & (63u >> N);
		for (int I = 0; I < N; ++I)
		{
			if (Text.empty() || (Text.front() & 192) != 128) return false;
			Code = Code * 64 + (Text.front() & 63);
			Text.remove_prefix(1);
		}
		if ((N == 2 && Code < 2048) || (N == 3 && Code < 65536) ||
			Code > 0x10ffff || (Code >= 0xd800 && Code <= 0xdfff)) return false;
	}
	return true;
}

struct FProfileReader
{
	View Remaining;
	FRailProfileDesc Data;
	bool Unsupported = false;
	std::string Field;

	void Skip()
	{
		Remaining.remove_prefix((std::min)(Remaining.size(), Remaining.find_first_not_of(" \t\r\n")));
	}
	bool Take(View Token)
	{
		Skip();
		if (!Remaining.starts_with(Token)) return false;
		Remaining.remove_prefix(Token.size());
		return true;
	}
	bool Number(double& Value, bool Integer = false)
	{
		Skip();
		const auto N = (std::min)(Remaining.size(), Remaining.find_first_not_of("0123456789-+.Ee"));
		auto S = Remaining.substr(0, N);
		if (S.starts_with("-")) S.remove_prefix(1);
		if (S.empty() || S.front() < '0' || S.front() > '9' ||
			(S.starts_with("0") && S.size() > 1 && S[1] >= '0' && S[1] <= '9') ||
			S.ends_with(".") || S.find(".e") != View::npos || S.find(".E") != View::npos ||
			(Integer && S.find_first_not_of("0123456789") != View::npos)) return false;
		auto End = Remaining.data() + N;
		auto Result = std::from_chars(Remaining.data(), End, Value);
		if (Result.ec != std::errc{} || Result.ptr != End || !std::isfinite(Value)) return false;
		Remaining.remove_prefix(N);
		return true;
	}
	bool String(std::string& Value)
	{
		if (!Take("\"")) return false;
		while (!Remaining.empty())
		{
			char C = Remaining.front();
			Remaining.remove_prefix(1);
			if (C == '"') return true;
			if (static_cast<unsigned char>(C) < 32) return false;
			if (C == '\\')
			{
				if (Remaining.empty()) return false;
				const auto Index = View("\"\\/bfnrt").find(Remaining.front());
				if (Index == View::npos) return false;
				C = "\"\\/\b\f\n\r\t"[Index];
				Remaining.remove_prefix(1);
			}
			Value += C;
		}
		return false;
	}
	template<class Func>
	bool Object(size_t Required, Func Read)
	{
		if (!Take("{")) return false;
		std::set<std::string> Keys;
		do
		{
			std::string Key;
			if (!String(Key) || !Keys.insert(Key).second || !Take(":")) return false;
			Field = Key;
			if (!Read(Key)) return false;
		} while (Take(","));
		return Take("}") && Keys.size() == Required;
	}
	template<class Func>
	bool Array(Func Read)
	{
		if (!Take("[")) return false;
		do { if (!Read()) return false; } while (Take(","));
		return Take("]");
	}
	bool Region(FProfileVertex& Point)
	{
		double Index;
		if (!Number(Index, true) || Index < 0 || Index > 255) return false;
		Point.Region = static_cast<std::uint8_t>(Index);
		return true;
	}
	bool Edge(FProfileVertex& Point, bool Json)
	{
		if (Take(Json ? "\"hard\"" : "hard")) Point.Edge = EProfileEdge::Hard;
		else if (Take(Json ? "\"soft\"" : "soft")) Point.Edge = EProfileEdge::Soft;
		else return false;
		return true;
	}
	bool Lod()
	{
		auto& Points = Data.Lods.emplace_back();
		auto& Deviation = Data.LodMaxDeviation.emplace_back();
		return Object(2, [&](View K)
		{
			if (K == "maxDeviation_m") return Number(Deviation) && Deviation >= 0;
			return K == "outline" && Array([&]
			{
				auto& P = Points.emplace_back();
				return Object(4, [&](View Key)
				{
					if (Key == "u") return Number(P.U);
					if (Key == "v") return Number(P.V);
					if (Key == "region") return Region(P);
					return Key == "edge" && Edge(P, true);
				});
			});
		});
	}
	bool Version()
	{
		double V;
		if (!Number(V, true)) return false;
		Unsupported = V != 1;
		return !Unsupported;
	}
	bool Json()
	{
		if (!Object(6, [&](View K)
		{
			if (K == "format") return Take("\"railway-rail-profile\"");
			if (K == "version") return Version();
			if (K == "units") return Take("\"m\"");
			if (K == "regions") return Array([&]
			{
				auto& Name = Data.Regions.emplace_back();
				return Data.Regions.size() <= 256 && String(Name) && !Name.empty() && Name.size() < 1024;
			});
			if (K == "lods") return Array([&]{ return Lod(); });
			return K == "provenance" && Object(5, [&](View Key)
			{
				if (Key == "source") return String(Data.Source);
				if (Key == "license") return String(Data.License);
				if (Key == "validity") return String(Data.Validity);
				if (Key == "notes") return String(Data.Notes);
				if (Key != "synthetic") return false;
				Data.bSynthetic = Take("true");
				return Data.bSynthetic || Take("false");
			});
		})) return false;
		Skip();
		return Remaining.empty();
	}
	bool Csv()
	{
		bool Header = false, VersionSeen = false;
		Data.bSynthetic = true;
		while (!Remaining.empty())
		{
			auto End = Remaining.find('\n');
			View Next = End == View::npos ? View{} : Remaining.substr(End + 1);
			Remaining = Remaining.substr(0, End);
			Skip();
			if (Take("#"))
			{
				if (Take("railway-rail-profile"))
				{
					if (VersionSeen || Header || !Take("v") || !Version()) return false;
					VersionSeen = true;
				}
				else Remaining = {};
			}
			else if (!Remaining.empty())
			{
				if (!Header)
				{
					if (!Take("lod,u_m,v_m,edge,region")) return false;
					Header = true;
				}
				else
				{
					double Index;
					FProfileVertex P{};
					if (!Number(Index, true) || Index < 0 || Index > static_cast<double>(Data.Lods.size()) ||
						Index + 1 < static_cast<double>(Data.Lods.size()) ||
						!Take(",") || !Number(P.U) || !Take(",") || !Number(P.V) ||
						!Take(",") || !Edge(P, false) || !Take(",") || !Region(P)) return false;
					if (static_cast<size_t>(Index) == Data.Lods.size())
					{
						Data.Lods.emplace_back();
						Data.LodMaxDeviation.push_back(0);
					}
					Data.Lods.back().push_back(P);
					while (Data.Regions.size() <= P.Region)
						Data.Regions.push_back("Region" + std::to_string(Data.Regions.size()));
				}
			}
			Skip();
			if (!Remaining.empty()) return false;
			Remaining = Next;
		}
		return !Data.Lods.empty();
	}
};

ERenderStatus ReadProfile(View Text, bool Json, FRailProfileDesc& Out, FRenderReport& Report)
{
	if (Text.starts_with("\xef\xbb\xbf")) Text.remove_prefix(3);
	FProfileReader Reader{};
	Reader.Remaining = Text;
	if (!ValidUtf8(Text) || !(Json ? Reader.Json() : Reader.Csv()))
	{
		const auto Pos = Reader.Remaining.data() ? static_cast<size_t>(Reader.Remaining.data() - Text.data()) : Text.size();
		const auto Line = 1 + std::count(Text.begin(), Text.begin() + Pos, '\n');
		Report.Issues.push_back({ERenderIssueSeverity::Error,
			Reader.Unsupported ? ERenderIssueCode::UnsupportedFormatVersion : ERenderIssueCode::ParseError,
			0, static_cast<double>(Line), 0, std::string(Json ? "JSON " : "CSV ") + "line " + std::to_string(Line) +
			(Reader.Unsupported ? " unsupported profile version" : " invalid profile data near " + Reader.Field)});
		return ERenderStatus::InvalidInput;
	}
	Reader.Data.RegionCount = static_cast<std::uint16_t>(Reader.Data.Regions.size());
	Out = std::move(Reader.Data);
	return ERenderStatus::Ok;
}
} // namespace

ERenderStatus ParseRailProfileCsv(View Text, FRailProfileDesc& Out, FRenderReport& Report)
{
	return ReadProfile(Text, false, Out, Report);
}

ERenderStatus ParseRailProfileJson(View Text, FRailProfileDesc& Out, FRenderReport& Report)
{
	return ReadProfile(Text, true, Out, Report);
}
} // namespace Railway::Rendering
