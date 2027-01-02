#pragma once

#include "RailwayTrackEditing.h"

/**
 * How well every joint holds at one moment, and which IDs are in use. Made before and after a step and compared, so that damage from before neither blocks work
 * elsewhere nor excuses new damage: a joint may stay as it is or get better, but never worse.
 */
struct URailwayTrackEditing::FJointCheck
{
	using FAsset = URailwayTrackGeometryDefinition;

	/** What separates two ends, the worst of all paths at a port. */
	struct FMisfit
	{
		double Distance = 0, Height = 0, Gauge = 0, Heading = 0, Grade = 0, Cant = 0;
		bool bReference = false; // the cant refers to something else

		FMisfit(const FRailwayEndView& A, const FRailwayEndView& B)
		{
			for (const auto& X : A.States)
				for (const auto& Y : B.States)
				{
					const auto Fit = Railway::Track::Compare(X.Leaving, Y.Leaving);
					Distance = FMath::Max(Distance, Fit.Distance);
					Height = FMath::Max(Height, Fit.Height);
					Heading = FMath::Max(Heading, Fit.Heading);
					Grade = FMath::Max(Grade, Fit.Grade);
					Cant = FMath::Max(Cant, Fit.Cant);
					Gauge = FMath::Max(Gauge, FMath::Abs(X.GaugeMeters - Y.GaugeMeters));
					bReference |= (A.End.IsPort() || B.End.IsPort()) && (X.Leaving.Cant != 0 || Y.Leaving.Cant != 0) && (X.CantPivot != Y.CantPivot || FMath::Abs(X.CantReferenceWidthMeters - Y.CantReferenceWidthMeters) > 1e-6);
				}
		}
		/** The slack only covers the rounding of a split or a turned track: a thousandth of what a healthy joint may have. */
		bool IsWorseThan(const FMisfit& Old) const
		{
			const auto Worse = [](double New, double Before, double Tolerance) { return New > Tolerance && New > Before + Tolerance * 1e-3; };
			return Worse(Distance, Old.Distance, 1e-6) || Worse(Height, Old.Height, 1e-6) || Worse(Gauge, Old.Gauge, 1e-6) || Worse(Heading, Old.Heading, 1e-8)
				|| Worse(Grade, Old.Grade, 1e-8) || Worse(Cant, Old.Cant, 1e-6) || (bReference && !Old.bReference);
		}
	};

	/** Whether an end is still where it was. If the other side cannot be read, it will be needed there again. */
	static bool IsSamePlace(const FRailwayEndView& Old, const FRailwayEndView& New)
	{
		return Railway::Track::Compare(New.Leaving(), Railway::Track::Reverse(Old.Leaving())).IsContinuous();
	}

	struct FState
	{
		FRailwayJointEnd A, B;
		TOptional<FRailwayEndView> X, Y; // unset: it does not exist or is not valid

		FText Why() const { return X && Y ? WhyNotMeeting(*X, *Y) : NSLOCTEXT("RailwayEditor", "JointMissing", "One of them does not exist or is not valid."); }
		bool IsWorseThan(const FState& Old) const
		{
			if (Old.X && Old.Y) return !X || !Y || Old.Why().IsEmpty() || FMisfit(*X, *Y).IsWorseThan(FMisfit(*Old.X, *Old.Y));
			const auto& Seen = Old.X ? Old.X : Old.Y;
			return Seen && !(X && IsSamePlace(*Seen, *X)) && !(Y && IsSamePlace(*Seen, *Y));
		}
	};
	TMap<FGuid, TArray<FState>> Joints; // one for each ID, unless the data are damaged
	TMap<FRailwayJointEnd, TArray<FGuid>> Uses; // also by records without a partner
	TMap<FGuid, int32> IdCount; // how often each ID of a segment, section or connection is used
	TMap<FName, int32> NameCount; // the same for tracks, turnouts and paths

	FJointCheck() = default;
	FJointCheck(TConstArrayView<const FAsset*> Assets, TFunctionRef<TOptional<FRailwayEndView>(const FRailwayJointEnd&)> Look)
	{
		Railway::Track::Unreal::ForEachJoint(Assets, [&](const auto&, const FGuid& Id, const FRailwayJointEnd& A, const FRailwayJointEnd& B) { Joints.FindOrAdd(Id).Add({A, B, Look(A), Look(B)}); });
		ForEachUse(Assets, [&](const FGuid& Id, const FRailwayJointEnd& End, bool) { Uses.FindOrAdd(End).Add(Id); });
		ForEachId(Assets, [this](const FGuid& Id) { ++IdCount.FindOrAdd(Id); });
		for (const auto* Asset : Assets)
		{
			if (!Asset) continue;
			for (const auto& Track : Asset->Tracks) ++NameCount.FindOrAdd(Track.Data.SegmentId);
			for (const auto& Turnout : Asset->Turnouts)
			{
				++NameCount.FindOrAdd(Turnout.TurnoutId);
				for (const auto& Path : Turnout.Paths) ++NameCount.FindOrAdd(Path.Data.SegmentId);
			}
		}
	}
	/** The open route. */
	explicit FJointCheck(URailwayTrackEditing& Owner) : FJointCheck(Owner.Loaded(), [&Owner](const FRailwayJointEnd& End) { return Owner.LookAt(End); }) {}

	/** Every ID that has to be unique in the route. */
	static void ForEachId(TConstArrayView<const FAsset*> Assets, TFunctionRef<void(const FGuid&)> Visit)
	{
		for (const auto* Asset : Assets)
		{
			if (!Asset) continue;
			for (const auto& Track : Asset->Tracks)
			{
				for (const auto& Element : Track.Data.HorizontalElements) Visit(Element.ElementId);
				for (const auto& Section : Track.Sections) Visit(Section.SectionId);
			}
			for (const auto& Turnout : Asset->Turnouts)
				for (const auto& Path : Turnout.Paths)
					for (const auto& Element : Path.Data.HorizontalElements) Visit(Element.ElementId);
			for (const auto& C : Asset->Connections) Visit(C.ConnectionId);
			for (const auto& C : Asset->TurnoutConnections) Visit(C.ConnectionId);
		}
	}
	/** Whether an ID is used more than once now, and more often than Before. */
	bool HasNewDoubles(const FJointCheck& Before) const
	{
		const auto More = [](const auto& Now, const auto& Old)
		{
			for (const auto& [Id, Count] : Now)
				if (Count > 1 && Count > Old.FindRef(Id)) return true;
			return false;
		};
		return More(IdCount, Before.IdCount) || More(NameCount, Before.NameCount);
	}

	/** Every end that a record names, also in damaged records. bClear: the record has exactly one partner. */
	static void ForEachUse(TConstArrayView<const FAsset*> Assets, TFunctionRef<void(const FGuid&, const FRailwayJointEnd&, bool bClear)> Visit)
	{
		for (const auto* Asset : Assets)
		{
			if (!Asset) continue;
			for (const auto& C : Asset->Connections)
			{
				const bool bClear = !C.TrackA.IsNone() && !C.TrackB.IsNone();
				if (!C.TrackA.IsNone()) Visit(C.ConnectionId, {C.TrackA, C.EndA}, bClear);
				if (!C.TrackB.IsNone()) Visit(C.ConnectionId, {C.TrackB, C.EndB}, bClear);
			}
			for (const auto& C : Asset->TurnoutConnections)
			{
				const bool bClear = C.A.IsSet() && C.Track.IsNone() == C.B.IsSet();
				if (C.A.IsSet()) Visit(C.ConnectionId, C.A, bClear);
				if (!C.Track.IsNone()) Visit(C.ConnectionId, {C.Track, C.End}, bClear);
				if (C.B.IsSet()) Visit(C.ConnectionId, C.B, bClear);
			}
		}
	}

	/** Empty: nothing got worse than Before. */
	FText WhyWorse(const FJointCheck& Before) const
	{
		for (const auto& [Id, States] : Joints)
			for (const auto& State : States)
			{
				const FText Why = State.Why();
				if (Why.IsEmpty()) continue;
				const auto* Old = Before.Joints.Find(Id);
				const auto IsSame = [&State](const FState& O) { return (O.A == State.A && O.B == State.B) || (O.A == State.B && O.B == State.A); };
				const FState* Was = Old ? Old->FindByPredicate(IsSame) : nullptr;
				if (!Was && Old && Old->Num() == 1) Was = &(*Old)[0]; // its ends have new names
				if (Was && !State.IsWorseThan(*Was)) continue;
				const auto NameOf = [](const TOptional<FRailwayEndView>& View, const FRailwayJointEnd& End) { return View ? View->Name : FText::FromString(End.ToString()); };
				return FText::Format(Was && !Was->Why().IsEmpty() ? NSLOCTEXT("RailwayEditor", "JointWorse", "The connection between '{0}' and '{1}' is damaged already and would get worse. {2} Repair it or disconnect it first.")
					: NSLOCTEXT("RailwayEditor", "JointWould", "'{0}' and '{1}' would not be connected any more. {2}"), NameOf(State.X, State.A), NameOf(State.Y, State.B), Why);
			}
		for (const auto& [End, Ids] : Uses)
		{
			if (Ids.Num() < 2) continue;
			bool bKnown = false;
			for (const auto& [OldEnd, OldIds] : Before.Uses)
			{
				if (OldIds.Num() < Ids.Num()) continue;
				auto Rest = OldIds;
				bKnown = !Ids.ContainsByPredicate([&Rest](const FGuid& Id) { return Rest.RemoveSingle(Id) == 0; });
				if (bKnown) break;
			}
			if (!bKnown) return NSLOCTEXT("RailwayEditor", "HistoryDoubled", "an end would be connected twice");
		}
		return {};
	}
};
