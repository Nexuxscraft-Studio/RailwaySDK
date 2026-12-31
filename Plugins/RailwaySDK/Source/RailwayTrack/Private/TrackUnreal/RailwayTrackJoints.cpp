#include "TrackUnreal/RailwayTrackJoints.h"

namespace Railway::Track::Unreal
{
FString FRailwayJointEnd::ToString() const
{
	return IsPort() ? FString::Printf(TEXT("The port %s of the turnout %s"), *Port.Port.ToString(), *Port.Turnout.ToString())
		: FString::Printf(TEXT("The %s of the track %s"), End == ERailwayTrackEnd::Start ? TEXT("start") : TEXT("end"), *Track.ToString());
}

TOptional<FRailwayJoint> JointAt(TConstArrayView<const URailwayTrackGeometryDefinition*> Assets, const FRailwayJointEnd& End)
{
	const auto Look = [&End](const FGuid& Id, const FRailwayJointEnd& A, const FRailwayJointEnd& B) -> TOptional<FRailwayJoint>
	{
		if (A == End) return FRailwayJoint{Id, B};
		if (B == End) return FRailwayJoint{Id, A};
		return {};
	};
	if (End.IsPort() && !End.Port.IsSet()) return {};
	for (const auto* Asset : Assets)
	{
		if (!Asset) continue;
		if (!End.IsPort())
			for (const auto& C : Asset->Connections)
				if (auto Found = Look(C.ConnectionId, {C.TrackA, C.EndA}, {C.TrackB, C.EndB})) return Found;
		for (const auto& C : Asset->TurnoutConnections)
		{
			if (C.Track.IsNone() && !C.B.IsSet()) continue; // no partner
			if (auto Found = Look(C.ConnectionId, C.A, C.Track.IsNone() ? FRailwayJointEnd(C.B) : FRailwayJointEnd(C.Track, C.End))) return Found;
		}
	}
	return {};
}

void ForEachJoint(TConstArrayView<const URailwayTrackGeometryDefinition*> Assets,
	TFunctionRef<void(const URailwayTrackGeometryDefinition&, const FGuid&, const FRailwayJointEnd&, const FRailwayJointEnd&)> Visit)
{
	for (const auto* Asset : Assets)
	{
		if (!Asset) continue;
		for (const auto& C : Asset->Connections) Visit(*Asset, C.ConnectionId, {C.TrackA, C.EndA}, {C.TrackB, C.EndB});
		for (const auto& C : Asset->TurnoutConnections)
			if (!C.Track.IsNone() || C.B.IsSet()) Visit(*Asset, C.ConnectionId, C.A, C.Track.IsNone() ? FRailwayJointEnd(C.B) : FRailwayJointEnd(C.Track, C.End));
	}
}

FRailwayJointIndex::FRailwayJointIndex(TConstArrayView<const URailwayTrackGeometryDefinition*> Assets)
{
	const auto Add = [this](const FGuid& Id, const FRailwayJointEnd& From, const FRailwayJointEnd& To)
	{
		if ((From.IsPort() && !From.Port.IsSet()) || Joints.Contains(From)) return; // the first one counts
		Joints.Add(From, {Id, To});
	};
	ForEachJoint(Assets, [&](const auto&, const FGuid& Id, const FRailwayJointEnd& A, const FRailwayJointEnd& B)
	{
		Add(Id, A, B);
		Add(Id, B, A);
	});
}

TArray<FRailwayPortState> PortStates(const FRailwayStoredTurnout& Turnout, FName Port)
{
	TArray<FRailwayPortState> Result;
	for (const auto& Path : Turnout.Paths)
	{
		if (Port.IsNone() || (Path.FromPort != Port && Path.ToPort != Port)) continue;
		FString Error;
		const auto Track = URailwayTrackGeometryDefinition::BuildTrack(Path.Data, Error);
		if (!Track) continue;
		const bool bStart = Path.FromPort == Port;
		const FEnd End = EndOf(*Track, bStart);
		Result.Add({Path.Data.SegmentId, bStart ? Reverse(End) : End, Path.Data.GaugeMeters, Path.Data.CantReferenceWidthMeters, Path.Data.CantPivot, Path.Data.GaugeMeasurementDepthMeters});
	}
	return Result;
}

void CheckStoredTurnout(const FRailwayStoredTurnout& Turnout, TArray<FString>& Out)
{
	TSet<FName> Switches;
	for (const auto& Setting : Turnout.NormalPositions)
	{
		bool bUsed = false;
		Switches.Add(Setting.Switch, &bUsed);
		if (Setting.Switch.IsNone() || Setting.Position.IsNone()) Out.Add(TEXT("a normal position has no switch or no position."));
		else if (bUsed) Out.Add(FString::Printf(TEXT("the switch %s has two normal positions."), *Setting.Switch.ToString()));
	}
	if (Turnout.Paths.IsEmpty()) Out.Add(TEXT("there are no paths."));
	TArray<FName> Ports;
	for (const auto& Path : Turnout.Paths)
	{
		const FString Name = TEXT("path ") + Path.Data.SegmentId.ToString();
		if (Path.Data.SegmentId.IsNone()) Out.Add(TEXT("a path has no ID."));
		if (Path.FromPort.IsNone() || Path.ToPort.IsNone() || Path.FromPort == Path.ToPort) Out.Add(Name + TEXT(" does not name two different ports."));
		Ports.AddUnique(Path.FromPort);
		Ports.AddUnique(Path.ToPort);
		TSet<FName> Needed;
		for (const auto& Setting : Path.Requires)
		{
			bool bUsed = false;
			Needed.Add(Setting.Switch, &bUsed);
			if (Setting.Position.IsNone() || !Switches.Contains(Setting.Switch)) Out.Add(FString::Printf(TEXT("%s needs the switch %s, which the turnout does not have, or no position of it."), *Name, *Setting.Switch.ToString()));
			else if (bUsed) Out.Add(FString::Printf(TEXT("%s needs the switch %s in two positions."), *Name, *Setting.Switch.ToString()));
		}
		if (!Path.Data.bDeriveStartPoses) Out.Add(Name + TEXT(": segments with own start poses are not supported in this asset."));
		FString Error;
		if (!URailwayTrackGeometryDefinition::BuildTrack(Path.Data, Error)) Out.Add(FString::Printf(TEXT("%s: %s."), *Name, *Error));
		if (FMath::Abs(Path.Data.GaugeMeters - Turnout.Paths[0].Data.GaugeMeters) > 1e-6) Out.Add(Name + TEXT(" has another gauge than the first one."));
	}
	Ports.Remove(NAME_None);
	for (const FName Port : Ports)
	{
		const auto States = PortStates(Turnout, Port);
		for (int32 I = 1; I < States.Num(); ++I)
		{
			const auto &A = States[0], &B = States[I];
			const FFit Fit = Compare(A.Leaving, Reverse(B.Leaving));
			if (!Fit.IsContinuous())
				Out.Add(FString::Printf(TEXT("the paths do not meet at the port %s: %g m apart, height %g m, direction %g rad, grade %g, cant %g m."), *Port.ToString(), Fit.Distance, Fit.Height, Fit.Heading, Fit.Grade, Fit.Cant));
			// Equal numbers mean other heights if the cant refers to something else.
			else if ((A.Leaving.Cant != 0 || B.Leaving.Cant != 0) && (A.CantPivot != B.CantPivot || FMath::Abs(A.CantReferenceWidthMeters - B.CantReferenceWidthMeters) > 1e-6))
				Out.Add(FString::Printf(TEXT("the cant of the paths at the port %s does not refer to the same width and pivot."), *Port.ToString()));
		}
	}
}
}
