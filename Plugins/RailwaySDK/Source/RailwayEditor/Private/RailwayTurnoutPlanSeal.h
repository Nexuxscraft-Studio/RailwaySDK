#pragma once

#include "Hash/CityHash.h"
#include "RailwayTurnoutPlacement.h"
#include "Serialization/ObjectWriter.h"

/** Recognizes a plan that is not what PlanInsertTurnout has calculated. Against mistakes of a caller, not against intent. */
struct FRailwayTurnoutPlanSeal
{
	static uint64 Of(const FRailwayTurnoutInsertPlan& Plan)
	{
		TArray<uint8> Bytes;
		FObjectWriter Writer(Bytes);
		const auto Put = [&Writer](auto Value) { Writer << Value; };
		const auto PutStruct = [&Writer](const auto& Value)
		{
			using T = std::decay_t<decltype(Value)>;
			T::StaticStruct()->SerializeItem(Writer, const_cast<T*>(&Value), nullptr);
		};
		const auto PutEnd = [&Put](const FRailwayJointEnd& End)
		{
			Put(End.Track);
			Put(uint8(End.End));
			Put(End.Port.Turnout);
			Put(End.Port.Port);
		};
		const auto PutTexts = [&Put](const TArray<FText>& Texts)
		{
			Put(Texts.Num());
			for (const auto& Text : Texts) Put(Text.ToString());
		};
		const auto& R = Plan.Request;
		Put(R.Definition.ToString());
		Put(uint8(R.Hand));
		Put(R.Name.ToString());
		Put(R.Track);
		Put(R.ToeStation);
		Put(R.bTowardsEnd);
		const auto& P = R.Place;
		for (const double Value : {P.PositionMeters.X, P.PositionMeters.Y, P.HeadingRadians, P.ElevationMeters, P.Grade, P.CantReferenceWidthMeters, P.GaugeMeasurementDepthMeters}) Put(Value);
		PutTexts(Plan.Problems);
		PutTexts(Plan.Notes);
		Put(Plan.From);
		Put(Plan.To);
		PutStruct(Plan.Turnout);
		Put(Plan.Rests.Num());
		for (const auto& Rest : Plan.Rests) PutStruct(Rest);
		for (const auto* End : {&Plan.EndAtFrom, &Plan.EndAtTo})
		{
			Put(End->IsSet());
			if (*End) PutEnd(**End);
		}
		Put(Plan.bAtEnd);
		Put(Plan.Moved.Num());
		for (const auto& Change : Plan.Moved)
		{
			Put(Change.From);
			Put(Change.To);
			Put(Change.Pieces.Num());
			for (const auto& Piece : Change.Pieces) Writer.Serialize(const_cast<Railway::Edit::FStationPiece*>(&Piece), sizeof(Piece));
		}
		Put(Plan.Base.IsSet());
		if (Plan.Base) PutStruct(*Plan.Base);
		for (const auto& Joint : Plan.Joints)
		{
			Put(Joint.IsSet());
			if (!Joint) continue;
			Put(Joint->ConnectionId);
			PutEnd(Joint->Partner);
		}
		const auto& V = Plan.Values;
		for (const double Value : {V.Gauge, V.LeadLength, V.Radius, V.Angle, V.ThroughLength, V.DivergingLeg}) Put(Value);
		Put(GetTypeHash(Plan.Route));
		Put(GetTypeHash(Plan.Asset));
		const uint64 Hash = CityHash64(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
		return Hash ? Hash : 1; // 0: never calculated
	}
	static void Set(FRailwayTurnoutInsertPlan& Plan) { Plan.Seal = Of(Plan); }
	static bool IsIntact(const FRailwayTurnoutInsertPlan& Plan) { return Plan.Seal && Plan.Seal == Of(Plan); }
};
