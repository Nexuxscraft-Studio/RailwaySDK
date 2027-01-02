#pragma once

#include "RailwayTrackEditing.h"

struct FRailwayLayMessage
{
	ERailwayIssueSeverity Severity = ERailwayIssueSeverity::Error;
	FText Text;
};

/** What the next click would do. Exists only in memory and is made again with every movement of the mouse. */
struct FRailwayLayPreview
{
	bool bShown = false;
	bool bValid = false; // a click is accepted
	TArray<Railway::Edit::FPart> Parts; // 0: laid by hand, then its parallels
	struct FCurve { TArray<FVector> Centre, Left, Right; };
	TArray<FCurve> Curves; // route-local metres
	FVector From = FVector::ZeroVector, To = FVector::ZeroVector; // shown if there is no part
	TOptional<FRailwayJointEnd> Snap; // the end or port that the mouse holds
	TArray<FText> Snaps; // active snaps in words
	bool bHeight = true; // the height of From is known
	TArray<FRailwayLayMessage> Messages;
	double HeightDifference = 0; // largest between a parallel and the reference, m

	bool HasWarnings() const { return Messages.ContainsByPredicate([](const auto& M) { return M.Severity == ERailwayIssueSeverity::Warning; }); }
	void Say(ERailwayIssueSeverity Severity, const FText& Text) { Messages.Add({Severity, Text}); bValid &= Severity != ERailwayIssueSeverity::Error; }
};

/**
 * Laying track step by step: start, preview, confirm, next segment. No input and no drawing, so that tests can use it without a viewport.
 * A preview changes neither assets nor level nor the undo history. Only Click does, in one undo step.
 */
class FRailwayTrackLaying
{
public:
	explicit FRailwayTrackLaying(URailwayTrackEditing& Editing);
	~FRailwayTrackLaying();

	/** Mouse pointer in the world. */
	void SetTarget(const FRay& World);
	/** The same without a viewport: a place in route-local metres. */
	void SetTarget(const FVector2D& Plan);
	/** Calculates the preview again with the current settings. */
	void Refresh();
	const FRailwayLayPreview& Preview() const { return Now; }

	/** Sets the start or confirms the preview. False: nothing was changed. */
	bool Click(FText& Error);
	/** Drops the preview; confirmed track stays. False if there was nothing to drop. */
	bool Cancel();
	/** Ends the track. The next click starts another one. False if no track was active. */
	bool Finish();
	bool IsActive() const { return !Lines.IsEmpty(); }
	/** Tracks of the current chain. */
	TArray<FName> TrackIds() const;

	void AdjustRadius(double Steps);
	void AdjustGradient(double Steps);
	void AdjustElevation(double Steps);

	/** Ends that fit and wait for a confirmation in Manual Connect. */
	const FRailwayJointPairs& Offered() const { return Pairs; }
	bool ConnectOffered(FText& Error);

	/** Lines for the panel: name and value of the preview. */
	TArray<TPair<FText, FText>> Values() const;
	FText Summary() const;

private:
	struct FLine
	{
		FName Track; // None: starts with the next click
		Railway::Edit::FEnd End;
		double Offset = 0;
	};
	void OnTracksChanged();
	void OnSettingsChanged();
	double GaugeOfSettings() const;
	void PreviewStart();
	void PreviewSegment();
	void Explain(const Railway::Edit::FIssue& Issue);
	bool StartAt(FRailwayLayPreview& Out, TArray<FLine>& OutLines, bool& bOutDirection, bool& bOutGrade, bool bAdopt, const Railway::Edit::FEnd* Fixed = nullptr);
	/** Name of what is connected with this end. */
	FText PartnerOf(const FRailwayJointEnd& End) const;
	/** Local height for a place from the settings, not from an end. */
	bool HeightAt(const FVector2D& Plan, double& Z, FRailwayLayPreview& Out) const;
	bool GaugeOf(Railway::Track::FTrackGaugeDesc& Out, FRailwayLayPreview& Say) const;
	void FindTarget();
	void AfterCommit();
	TArray<double> Offsets() const;

	URailwayTrackEditing& Editing;
	TArray<FLine> Lines; // empty: waiting for a start
	bool bHasDirection = false, bHasGrade = false;
	TOptional<FRailwayJointEnd> StartedAt;
	FGuid Group;
	Railway::Track::FTrackGaugeDesc Gauge;
	double GaugeSetting = 0; // of the settings when the track was started
	TOptional<Railway::Edit::FEnd> StartEnd; // of a free start

	TOptional<FRay> Ray;
	TOptional<FVector2D> Plan; // under the mouse, before snapping
	TOptional<FRailwayJointEnd> Held;
	int32 HeldOf = 0; // ends that were close enough
	FRailwayLayPreview Now;
	FRailwayJointPairs Pairs;
	FDelegateHandle Tracks, Settings;
	FText Notice;
	bool bBusy = false;
};
