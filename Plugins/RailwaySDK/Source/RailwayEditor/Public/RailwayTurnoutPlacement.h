#pragma once

#include "RailwayTrackEditing.h"
#include "RailwayTurnoutDefinition.h"
#include "TurnoutUnreal/RailwayTurnoutConversion.h"

// What inserting or removing a turnout would do. A plan is only calculated: it needs no undo step and changes no data, so a
// preview can make one for every movement of the mouse. URailwayTrackEditing carries it out.

/** What to insert, and where. Metres and radians, route-local. */
struct FRailwayTurnoutRequest
{
	TSoftObjectPtr<URailwayTurnoutDefinition> Definition;
	ERailwayTurnoutHand Hand = ERailwayTurnoutHand::Right; // seen from Toe, whatever the direction of the track is
	FText Name; // empty: the next free one

	/** None: free, at Place, with three open ports. */
	FName Track;
	/** Station of the port Toe. It may lie outside of the track if the turnout then begins or ends at an open end. Never changed; only a border closer than 1e-6 m is meant exactly. */
	double ToeStation = 0;
	bool bTowardsEnd = true; // the frog lies at larger stations than Toe

	/** Only without a track. A width of 0 stands for the usual one of the gauge. */
	Railway::Turnouts::Unreal::FTurnoutPlace Place;
};

struct FRailwayTurnoutInsertPlan
{
	FRailwayTurnoutRequest Request;
	TArray<FText> Problems; // empty: possible
	TArray<FText> Notes;

	double From = 0, To = 0; // stations of the turnout on the present track; outside of it: added there
	FRailwayStoredTurnout Turnout; // with the IDs that it will have
	TArray<FRailwayStoredTrack> Rests; // what remains of the track, in its direction: none, one or two
	TOptional<FRailwayTrackEnd> EndAtFrom, EndAtTo; // the ends that will be connected with the turnout
	bool bAtEnd = false; // the turnout begins at an end of the track, which stays as it is
	TArray<FRailwayStationChange> Moved;

	// What the plan was made from. It is refused if any of it is different now.
	TOptional<FRailwayStoredTrack> Base;
	TOptional<Railway::Track::Unreal::FRailwayJoint> Joints[2]; // at start and end of the track
	Railway::Turnouts::FTurnoutPathValues Values;
	TWeakObjectPtr<const UObject> Route, Asset; // the open route, and the asset of the track

	bool IsValid() const { return Problems.IsEmpty(); }
	/** The port on the side of the smaller stations. */
	FRailwayTurnoutPort PortAt(bool bAtFrom) const;

private:
	friend struct FRailwayTurnoutPlanSeal;
	uint64 Seal = 0; // over everything above. A plan is carried out as it was calculated, so a changed one is refused.
};

struct FRailwayTurnoutRemovePlan
{
	FName Turnout;
	TArray<FText> Problems, Notes;

	FRailwayStoredTrack Track; // the main track as it will be, with its ID
	bool bOwnTrack = false; // the former through path stays a track of its own, connected with its neighbours
	bool bIsNew = false; // no neighbour goes on: Track gets a new ID
	FName Joined; // the neighbour that becomes a part of Track; None: none
	TArray<TPair<FRailwayJointEnd, TOptional<FRailwayJointEnd>>> Ends; // new names; empty: that joint disappears
	TArray<FRailwayStationChange> Moved;

	bool IsValid() const { return Problems.IsEmpty(); }
};
