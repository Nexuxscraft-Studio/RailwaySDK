#pragma once

#include "TrackCore/TrackEnds.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"

// What is connected where. Pure functions over the saved data, without editor, actors or loading, so that rendering, physics
// and the later network ask the same question as the editor.
namespace Railway::Track::Unreal
{
/** End of a track or port of a turnout: whatever can be joined. */
struct FRailwayJointEnd
{
	/** None: it is a port. */
	FName Track;
	ERailwayTrackEnd End = ERailwayTrackEnd::Start;
	FRailwayTurnoutPort Port;

	FRailwayJointEnd() = default;
	FRailwayJointEnd(FName InTrack, ERailwayTrackEnd InEnd) : Track(InTrack), End(InEnd) {}
	FRailwayJointEnd(const FRailwayTurnoutPort& InPort) : Port(InPort) {}

	bool IsPort() const { return Track.IsNone(); }
	RAILWAYTRACK_API FString ToString() const;
	friend bool operator==(const FRailwayJointEnd& A, const FRailwayJointEnd& B)
	{
		return A.Track == B.Track && (A.IsPort() ? A.Port == B.Port : A.End == B.End);
	}
	friend uint32 GetTypeHash(const FRailwayJointEnd& E)
	{
		return E.IsPort() ? HashCombine(GetTypeHash(E.Port.Turnout), GetTypeHash(E.Port.Port)) : HashCombine(GetTypeHash(E.Track), uint32(E.End));
	}
};

struct FRailwayJoint
{
	FGuid ConnectionId;
	FRailwayJointEnd Partner;
};

/**
 * What is connected with this end or port, or nothing. The only place that knows that there are two arrays of connections.
 * Give all geometry assets of the route: a joint is saved in one of them only. In damaged data with several partners the first
 * one counts, in the order of the assets; the check of the asset reports them.
 */
RAILWAYTRACK_API TOptional<FRailwayJoint> JointAt(TConstArrayView<const URailwayTrackGeometryDefinition*> Assets, const FRailwayJointEnd& End);

/** Every joint with both sides, in the order in which JointAt searches. Records without a partner are left out. */
RAILWAYTRACK_API void ForEachJoint(TConstArrayView<const URailwayTrackGeometryDefinition*> Assets,
	TFunctionRef<void(const URailwayTrackGeometryDefinition& Asset, const FGuid& ConnectionId, const FRailwayJointEnd& A, const FRailwayJointEnd& B)> Visit);

/** The answers of JointAt for many questions, without a search for each. A copy of the present state: make it again after a change. */
class FRailwayJointIndex
{
public:
	FRailwayJointIndex() = default;
	RAILWAYTRACK_API explicit FRailwayJointIndex(TConstArrayView<const URailwayTrackGeometryDefinition*> Assets);
	const FRailwayJoint* Find(const FRailwayJointEnd& End) const { return Joints.Find(End); }

private:
	TMap<FRailwayJointEnd, FRailwayJoint> Joints;
};

/** A port as one path sees it. */
struct FRailwayPortState
{
	FName Path;
	/** In the direction that leaves the turnout, as for the ends of tracks. */
	FEnd Leaving;
	double GaugeMeters = 0, CantReferenceWidthMeters = 0;
	ERailwayCantPivot CantPivot = ERailwayCantPivot::Centerline;
	double GaugeMeasurementDepthMeters = 0;
};

/** One entry for each path at the port, in the saved order; paths that cannot be built are left out. Only their curvature may differ. */
RAILWAYTRACK_API TArray<FRailwayPortState> PortStates(const FRailwayStoredTurnout& Turnout, FName Port);

/** Everything about one turnout that can be said without its definition and without other data. Adds one text for each problem. */
RAILWAYTRACK_API void CheckStoredTurnout(const FRailwayStoredTurnout& Turnout, TArray<FString>& OutProblems);
}
