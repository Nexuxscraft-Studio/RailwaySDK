#include "TurnoutUnreal/RailwayTurnoutConversion.h"
#include "TrackUnreal/RailwayTrackConversion.h"

namespace Railway::Turnouts::Unreal
{
static_assert(int(ERailwayCheckKind::Invalid) == int(ETurnoutIssueKind::Invalid) && int(ERailwayCheckKind::Unsupported) == int(ETurnoutIssueKind::Unsupported)
	&& int(ERailwayCheckKind::Warning) == int(ETurnoutIssueKind::Warning) && int(ERailwayCheckKind::Information) == int(ETurnoutIssueKind::Information)
	&& int(ERailwayCheckKind::NotChecked) == int(ETurnoutIssueKind::NotChecked));

ETurnoutHand ToHand(ERailwayTurnoutHand Hand) { return Hand == ERailwayTurnoutHand::Left ? ETurnoutHand::Left : ETurnoutHand::Right; }
ERailwayTurnoutHand FromHand(ETurnoutHand Hand) { return Hand == ETurnoutHand::Left ? ERailwayTurnoutHand::Left : ERailwayTurnoutHand::Right; }

namespace
{
const TCHAR* Sentence(ETurnoutIssueCode Code)
{
	using E = ETurnoutIssueCode;
	switch (Code)
	{
	case E::NonFinite: return TEXT("must be a finite number");
	case E::GaugeInvalid: return TEXT("is not a possible gauge, reference width or measuring depth");
	case E::RadiusInvalid: return TEXT("is too small");
	case E::AngleInvalid: return TEXT("must lie between 0 and a right angle");
	case E::LegNegative: return TEXT("is not set or negative");
	case E::ElementTooShort: return TEXT("is too short for a segment of track");
	case E::RatioConflict: return TEXT("does not agree with the angle");
	case E::ThroughEndsBeforeFrog: return TEXT("ends before the frog point; the through path must be longer");
	case E::DivergingEndsBeforeFrog: return TEXT("ends before the frog point; the branch must be longer");
	case E::NoCrossing: return TEXT("has no frog, because the rails do not cross");
	case E::FrogBluntInvalid: return TEXT("must be larger than 0");
	case E::FrogNotUnique: return TEXT("has more than one crossing of the frog rails");
	case E::CrossingTooFlat: return TEXT("has rails that cross at too flat an angle");
	case E::FlangewayInvalid: return TEXT("is not possible; flangeways must be larger than 0 and together narrower than the gauge");
	case E::BladeTipInvalid: return TEXT("must be larger than 0 and smaller than the width of the rail head");
	case E::BladeTooShort: return TEXT("ends before the blade has its full head; the blade must be longer");
	case E::RailFeetAtPort: return TEXT("lies so close behind the frog that the feet of the two inner rails overlap");
	case E::BladeReachesFrog: return TEXT("reaches into the frog; the blade must be shorter");
	case E::ThrowInvalid: return TEXT("is not a possible opening for this blade");
	case E::HeelZoneInvalid: return TEXT("must be larger than 0 and not longer than the blade");
	case E::DropInvalid: return TEXT("is not a possible lowering");
	case E::ElementNotSupported: return TEXT("contains a form that this version of the SDK cannot calculate");
	case E::ThroughNotStraight: return TEXT("is not straight, which this version of the SDK cannot calculate");
	case E::ThroughCanted: return TEXT("has cant, which this version of the SDK cannot calculate");
	case E::ThroughVerticalCurve: return TEXT("has a vertical curve, which this version of the SDK cannot calculate");
	case E::PlaneMismatch: return TEXT("of the branch does not lie in the common plane of both paths");
	case E::PivotUnsupported: return TEXT("has cant around the low rail, which this version of the SDK cannot calculate");
	case E::BladeGapSmall: return TEXT("has less free width beside the open blade than required");
	case E::CheckRailTooShort: return TEXT("does not guide over the whole gap at the frog");
	case E::NoseUnprotected: return TEXT("lets the flange touch the frog point");
	case E::FlangeDoesNotFit: return TEXT("has no room for the flange");
	case E::WheelsetJams: return TEXT("is too narrow between wing rail and check rail for the wheelset");
	case E::OpenBladeTouched: return TEXT("can be touched by the wheel at the open blade");
	case E::AdverseCrossSlope: return TEXT("falls towards the frog, so the branch slopes outwards");
	case E::WheelsetNotGiven: return TEXT("is not given, so flanges and flangeways were not compared");
	case E::NotConverged: return TEXT("could not be calculated within the limits of the search");
	case E::GuardRailInvalid: return TEXT("has a length or flare that is negative or leaves its path");
	case E::WheelsetInvalid: return TEXT("has contradictory values, so it was not used");
	case E::PathsInvalid: return TEXT("do not form a turnout");
	case E::CheckNotMade: return TEXT("is not set, so the check that needs it was not made");
	}
	return TEXT("has a problem");
}

/** Values that are no field of the definition get words, the others the name that the asset window shows. */
FString NameOf(const std::string& Field)
{
	if (Field == "FootReach") return TEXT("The width of the rail foot");
	if (Field == "Wheelset") return TEXT("A wheelset");
	return UTF8_TO_TCHAR(Field.c_str());
}

FString Code(ETurnoutIssueCode Issue) { return UTF8_TO_TCHAR(ToString(Issue)); }

bool HasErrors(const FTurnoutReport& Report, FRailwayFindings& Findings)
{
	AddReport(Report, Findings);
	return Report.HasErrors();
}

/** 0 means "not set" in the definition and nothing in TurnoutCore. */
std::optional<double> IfSet(double Value) { return Value == 0 ? std::optional<double>() : Value; }

/** Form that the saved data of a simple turnout have. */
struct FSimplePath { FName To; const TCHAR* Name; };
const FSimplePath SimplePaths[] = {{RailwayTurnoutNames::Through, TEXT("Through")}, {RailwayTurnoutNames::Diverging, TEXT("Diverging")}};
}

void AddReport(const FTurnoutReport& Report, FRailwayFindings& Findings)
{
	for (const FTurnoutIssue& I : Report.Issues)
	{
		const FString Field = UTF8_TO_TCHAR(I.Field.c_str());
		FString Text = NameOf(I.Field) + TEXT(" ") + Sentence(I.Code);
		if (I.Value != 0 || I.Limit != 0) Text += FString::Printf(TEXT(" (%.6g"), I.Value) + (I.Limit != 0 ? FString::Printf(TEXT(", limit %.6g)"), I.Limit) : FString(TEXT(")")));
		Findings.Add(static_cast<ERailwayCheckKind>(I.Kind), FName(Code(I.Code)), Field, Text + TEXT("."));
	}
}

bool ToValues(const URailwayTurnoutDefinition& D, double HeadWidth, FTurnoutPathValues& OutPaths, FTurnoutPartValues& OutParts, FRailwayFindings& Findings)
{
	FRailwayFindings Own;
	D.Check(Own);
	if (D.SchemaVersion != D.GetCurrentSchemaVersion()) Own.Add(ERailwayCheckKind::Unsupported, TEXT("SchemaVersion"), TEXT("SchemaVersion"), TEXT("The turnout definition was saved by another version of the SDK."));
	if (Own.HasErrors())
	{
		Findings.Items.Append(Own.Items.FilterByPredicate([](const auto& F) { return F.Kind <= ERailwayCheckKind::Unsupported; }));
		return false;
	}
	OutPaths = {D.GaugeMeters, D.LeadLengthMeters, D.RadiusMeters, D.AngleRadians, D.ThroughLengthMeters, D.DivergingLegMeters};

	FTurnoutPartValues P;
	P.HeadWidth = D.HeadWidthMeters > 0 ? D.HeadWidthMeters : HeadWidth;
	P.TipThickness = D.TipThicknessMeters;
	P.BladeLength = D.BladeLengthMeters;
	P.Throw = D.ThrowMeters;
	P.Heel = D.HeelType == ERailwayBladeHeel::Pivoted ? EHeelType::Pivoted : EHeelType::Flexible;
	P.HeelLength = P.Heel == EHeelType::Flexible ? D.HeelLengthMeters : 0;
	P.FrogFlangeway = D.FrogFlangewayMeters;
	P.CheckFlangeway = D.CheckFlangewayMeters;
	P.FrogBluntWidth = D.FrogBluntWidthMeters;
	P.BladeFlangeway = IfSet(D.BladeFlangewayMeters);
	P.FlangewayDepth = IfSet(D.FlangewayDepthMeters);
	const auto CheckRail = [](const FRailwayCheckRailShape& R) { return FCheckRailValues{R.LengthBeforeMeters, R.LengthAfterMeters, R.FlareLengthMeters, R.FlareWidthMeters}; };
	P.WingRail = FWingRailValues{D.WingRail.LengthAfterMeters, D.WingRail.FlareLengthMeters, D.WingRail.FlareWidthMeters};
	P.CheckRailThrough = CheckRail(D.CheckRailThrough);
	P.CheckRailDiverging = CheckRail(D.CheckRailDiverging);
	P.BladeTopDrop = {D.BladeTopDrop.DepthMeters, D.BladeTopDrop.LengthMeters};
	P.FrogPointDrop = {D.FrogPointDrop.DepthMeters, D.FrogPointDrop.LengthMeters};
	P.CheckRailRaise = D.CheckRailRaiseMeters;
	OutParts = P;
	return true;
}

TOptional<FRailSection> LoadRailSection(const URailwayTurnoutDefinition& D, double Depth)
{
	const auto* Construction = D.Construction.LoadSynchronous();
	const auto* Profile = D.RailProfile.LoadSynchronous();
	if (!Profile && Construction) Profile = Construction->RailProfile.LoadSynchronous();
	if (!Profile || Profile->Lods.IsEmpty()) return {};
	std::vector<Track::FTrackVec2> Outline;
	for (const auto& Point : Profile->Lods[0].Outline) Outline.push_back({Point.PositionMeters.X, Point.PositionMeters.Y});
	const auto Section = MeasureRail(Outline, Construction ? Construction->RailInclinationRadians : 0, Depth);
	return Section ? TOptional<FRailSection>(*Section) : TOptional<FRailSection>();
}

bool MakeStoredTurnout(const URailwayTurnoutDefinition& D, ERailwayTurnoutHand Hand, const FTurnoutPlace& Place, FRailwayStoredTurnout& Out, FRailwayFindings& Findings)
{
	if (Hand > ERailwayTurnoutHand::Left)
	{
		Findings.Add(ERailwayCheckKind::Unsupported, TEXT("UnknownValue"), TEXT("Hand"), TEXT("The side of the branch is not known to this version of the SDK."));
		return false;
	}
	FTurnoutPathValues Values;
	FTurnoutPartValues Parts;
	if (!ToValues(D, 0, Values, Parts, Findings)) return false;
	FTurnoutReport Report;
	auto Plan = MakeTurnoutPlan(Values, ToHand(Hand), {Place.ElevationMeters, Place.Grade, Place.CantReferenceWidthMeters}, Report);
	if (HasErrors(Report, Findings) || !Plan) return false;
	Plan->GaugeMeasurementDepth = Place.GaugeMeasurementDepthMeters;
	Report = {};
	const auto Paths = MakeAlignments(*Plan, {{Place.PositionMeters.X, Place.PositionMeters.Y}, Place.HeadingRadians}, [] { return Track::Unreal::ToElementId(FGuid::NewGuid()); }, Report);
	if (HasErrors(Report, Findings) || !Paths) return false;

	FRailwayStoredTurnout New;
	New.TurnoutId = URailwayTrackGeometryDefinition::NewTurnoutId();
	New.Definition = &D;
	New.Hand = Hand;
	New.NormalPositions.Add({RailwayTurnoutNames::Main, RailwayTurnoutNames::Through});
	const Track::FTrackAlignmentDesc* Descs[] = {&Paths->Through, &Paths->Diverging};
	for (int32 I = 0; I < 2; ++I)
	{
		auto& Path = New.Paths.AddDefaulted_GetRef();
		Path.FromPort = RailwayTurnoutNames::Toe;
		Path.ToPort = SimplePaths[I].To;
		Path.Requires.Add({RailwayTurnoutNames::Main, SimplePaths[I].To});
		Track::Unreal::FromDesc(*Descs[I], Path.Data);
		Path.Data.SegmentId = URailwayTrackGeometryDefinition::NewPathId();
		FString Error;
		if (!URailwayTrackGeometryDefinition::BuildTrack(Path.Data, Error))
		{
			Findings.Add(ERailwayCheckKind::Invalid, TEXT("PathsInvalid"), SimplePaths[I].Name, FString::Printf(TEXT("The path %s cannot be built: %s."), SimplePaths[I].Name, *Error));
			return false;
		}
	}
	Out = MoveTemp(New);
	return true;
}

TOptional<FTurnoutPlan> ReadStoredTurnout(const FRailwayStoredTurnout& Turnout, FRailwayFindings& Findings)
{
	const int32 Before = Findings.Items.Num();
	const auto Fail = [&](ERailwayCheckKind Kind, const TCHAR* Name, const FString& Field, const FString& Text) { Findings.Add(Kind, Name, Field, Text); };
	if (Turnout.Hand > ERailwayTurnoutHand::Left) Fail(ERailwayCheckKind::Unsupported, TEXT("UnknownValue"), TEXT("Hand"), TEXT("The side of the branch is not known to this version of the SDK."));
	// More ports or paths belong to a type that this version does not know. They are not damaged.
	if (Turnout.Paths.Num() != 2) Fail(ERailwayCheckKind::Unsupported, TEXT("NotSimple"), TEXT("Paths"), FString::Printf(TEXT("The turnout has %d paths. This version of the SDK knows only turnouts with two."), Turnout.Paths.Num()));
	const auto& Normal = Turnout.NormalPositions;
	if (Normal.Num() != 1 || Normal[0].Switch != RailwayTurnoutNames::Main || (Normal[0].Position != RailwayTurnoutNames::Through && Normal[0].Position != RailwayTurnoutNames::Diverging))
		Fail(ERailwayCheckKind::Unsupported, TEXT("NotSimple"), TEXT("NormalPositions"), TEXT("The turnout needs the switch Main with the normal position Through or Diverging."));
	FTurnoutAlignments Stored;
	Track::FTrackAlignmentDesc* Descs[] = {&Stored.Through, &Stored.Diverging};
	for (int32 I = 0; I < 2; ++I)
	{
		const auto& [To, Name] = SimplePaths[I];
		const auto* Path = Turnout.Paths.FindByPredicate([To](const auto& P) { return P.FromPort == RailwayTurnoutNames::Toe && P.ToPort == To; });
		if (!Path)
		{
			Fail(ERailwayCheckKind::Unsupported, TEXT("NotSimple"), Name, FString::Printf(TEXT("The turnout has no path from Toe to %s."), Name));
			continue;
		}
		if (Path->Requires.Num() != 1 || Path->Requires[0].Switch != RailwayTurnoutNames::Main || Path->Requires[0].Position != To)
			Fail(ERailwayCheckKind::Invalid, TEXT("WrongSwitch"), Name, FString::Printf(TEXT("The path to %s must need exactly the position %s of the switch Main."), Name, Name));
		TArray<FText> Errors;
		if (!Track::Unreal::ToDesc(Path->Data, *Descs[I], Errors))
			for (const FText& E : Errors) Fail(ERailwayCheckKind::Invalid, TEXT("PathsInvalid"), Name, FString::Printf(TEXT("The path to %s: %s."), Name, *E.ToString()));
	}
	if (Findings.Items.Num() != Before) return {};

	FTurnoutReport Report;
	FTurnoutPathReports PathReports;
	const auto Plan = ReadAlignments(Stored, Report, &PathReports);
	AddReport(Report, Findings);
	const Track::FTrackBuildReport* Reports[] = {&PathReports.Through, &PathReports.Diverging};
	for (int32 I = 0; I < 2; ++I)
		for (const auto& Issue : Reports[I]->Issues)
		{
			const bool bError = Issue.Severity == Track::ETrackIssueSeverity::Error;
			if (!bError && Issue.Severity != Track::ETrackIssueSeverity::Warning) continue;
			Findings.Add(bError ? ERailwayCheckKind::Invalid : ERailwayCheckKind::Warning, TEXT("PathGeometry"), SimplePaths[I].Name,
				FString::Printf(TEXT("The path to %s, %s at %.3f m: %g (limit %g)."), SimplePaths[I].Name, UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit));
		}
	if (!Plan) return {};
	if (Plan->Hand != ToHand(Turnout.Hand))
	{
		Fail(ERailwayCheckKind::Invalid, TEXT("HandMismatch"), TEXT("Hand"), TEXT("The branch turns to the other side than the turnout says."));
		return {};
	}
	return TOptional<FTurnoutPlan>(*Plan);
}

std::shared_ptr<const FTurnoutLayout> CompileStoredTurnout(const FRailwayStoredTurnout& Turnout, const URailwayTurnoutDefinition& Definition,
	const TOptional<FRailSection>& Rail, bool bForDisplay, const std::optional<FWheelsetValues>& Wheelset, FRailwayFindings& Findings)
{
	FTurnoutPathValues Ignored; // the saved paths decide
	FTurnoutPartValues Parts;
	const bool bValues = ToValues(Definition, Rail ? Rail->HeadWidth : 0, Ignored, Parts, Findings);
	const auto Plan = ReadStoredTurnout(Turnout, Findings);
	if (!bValues || !Plan) return nullptr;
	if (!(Parts.HeadWidth > 0))
	{
		Findings.Add(ERailwayCheckKind::Invalid, TEXT("NoHeadWidth"), TEXT("HeadWidthMeters"), TEXT("The width of the rail head is not known: there is no usable rail profile and HeadWidthMeters is not set."));
		return nullptr;
	}
	FTurnoutChecks Checks;
	Checks.bForDisplay = bForDisplay;
	if (Rail) Checks.FootReach = Rail->FootReach;
	Checks.Wheelset = Wheelset;
	FTurnoutReport Report;
	auto Layout = CompileTurnout(*Plan, Parts, Checks, Report);
	AddReport(Report, Findings);
	return Layout;
}

TOptional<FTurnoutDifference> CompareWithDefinition(const FRailwayStoredTurnout& Turnout, const URailwayTurnoutDefinition& Definition, FRailwayFindings& Findings)
{
	// Tolerances of DATA_DEFINITIONS section 6.1.
	constexpr double SameGauge = 1e-6, SameLength = 2e-6, SameCurvature = 1e-9;
	const auto Stored = ReadStoredTurnout(Turnout, Findings);
	FTurnoutPathValues Values;
	FTurnoutPartValues Parts;
	if (!Stored || !ToValues(Definition, 0, Values, Parts, Findings)) return {};
	const bool bGauge = FMath::Abs(Stored->Gauge - Values.Gauge) > SameGauge;
	if (bGauge)
		Findings.Add(ERailwayCheckKind::Invalid, TEXT("GaugeDiffers"), TEXT("GaugeMeters"), FString::Printf(TEXT("The paths have a gauge of %.6g m, the definition %s has %.6g m."), Stored->Gauge, *Definition.GetName(), Values.Gauge));
	Values.Gauge = Stored->Gauge; // centre lines do not depend on it, and the cant reference width of the track belongs to the old gauge
	FTurnoutReport Report;
	const auto Now = MakeTurnoutPlan(Values, Stored->Hand, Stored->Plane, Report);
	if (HasErrors(Report, Findings) || !Now) return {};

	FTurnoutDifference Result;
	const auto &A = Stored->Diverging.GetSegments(), &B = Now->Diverging.GetSegments();
	Result.bDiffers = bGauge || FMath::Abs(Stored->Through.GetLength() - Now->Through.GetLength()) > SameLength || A.size() != B.size();
	for (size_t I = 0; I < A.size() && !Result.bDiffers; ++I)
		Result.bDiffers = FMath::Abs(A[I].Length - B[I].Length) > SameLength || FMath::Abs(A[I].Curvature - B[I].Curvature) > SameCurvature || (A[I].Curvature == 0) != (B[I].Curvature == 0);
	const auto Move = [](const FPlanPath& X, const FPlanPath& Y) { return Track::Length(X.Evaluate(X.GetLength()).Position - Y.Evaluate(Y.GetLength()).Position); };
	Result.ThroughMove = Move(Stored->Through, Now->Through);
	Result.BranchMove = Move(Stored->Diverging, Now->Diverging);
	if (Result.bDiffers)
		Findings.Add(ERailwayCheckKind::Warning, TEXT("DefinitionChanged"), TEXT("Definition"), FString::Printf(TEXT("'%s' was placed with other values of the definition %s. With the present values the branch would end %.6f m and the through path %.6f m away from its place. Nothing was moved."),
			*Turnout.DisplayName.ToString(), *Definition.GetName(), Result.BranchMove, Result.ThroughMove));
	return Result;
}

void CheckLayout(const URailwayTurnoutDefinition& Definition, FRailwayFindings& Findings, double Depth)
{
	const auto Rail = LoadRailSection(Definition, Depth);
	FTurnoutPathValues Values;
	FTurnoutPartValues Parts;
	FRailwayFindings Known; // reported by Check already
	if (!ToValues(Definition, Rail ? Rail->HeadWidth : 0, Values, Parts, Known))
	{
		Findings.Add(ERailwayCheckKind::NotChecked, TEXT("Layout"), TEXT("Layout"), TEXT("The geometry was not calculated, because values are missing or not valid."));
		return;
	}
	if (!(Parts.HeadWidth > 0))
	{
		Findings.Add(ERailwayCheckKind::Invalid, TEXT("NoHeadWidth"), TEXT("HeadWidthMeters"), TEXT("The width of the rail head is not known: there is no usable rail profile and HeadWidthMeters is not set."));
		return;
	}
	if (Rail && Definition.HeadWidthMeters > 0 && FMath::Abs(Rail->HeadWidth - Definition.HeadWidthMeters) > 1e-6)
		Findings.Add(ERailwayCheckKind::Warning, TEXT("HeadWidthDiffers"), TEXT("HeadWidthMeters"), FString::Printf(TEXT("HeadWidthMeters is %.6g m, but the rail profile is %.6g m wide. HeadWidthMeters is used."), Definition.HeadWidthMeters, Rail->HeadWidth));
	FTurnoutChecks Checks;
	Checks.bForDisplay = Rail.IsSet();
	if (Rail) Checks.FootReach = Rail->FootReach;
	FTurnoutReport Report;
	// The left turnout is the mirror image, so one hand is enough. Level, because the gradient belongs to the place.
	CompileTurnout(Values, ETurnoutHand::Right, {}, Parts, Checks, Report);
	AddReport(Report, Findings);
	if (Rail) Findings.Add(ERailwayCheckKind::Information, TEXT("AssumedDepth"), TEXT("GaugeMeasurementDepth"), FString::Printf(TEXT("The rail profile was measured %.4g m below its top. A placed turnout uses the depth of its track."), Depth));
}

void CheckTurnout(const FRailwayStoredTurnout& Turnout, FRailwayFindings& Findings)
{
	const auto* Definition = Turnout.Definition.LoadSynchronous();
	if (!Definition)
	{
		// The paths stay usable. Only the parts cannot be shown or checked.
		Findings.Add(ERailwayCheckKind::Invalid, TEXT("NoDefinition"), TEXT("Definition"), Turnout.Definition.IsNull() ? FString(TEXT("The turnout has no definition."))
			: FString::Printf(TEXT("The definition of the turnout cannot be loaded: %s."), *Turnout.Definition.ToString()));
		ReadStoredTurnout(Turnout, Findings);
		return;
	}
	const auto Rail = LoadRailSection(*Definition, Turnout.Paths.IsEmpty() ? 0 : Turnout.Paths[0].Data.GaugeMeasurementDepthMeters);
	CompileStoredTurnout(Turnout, *Definition, Rail, Rail.IsSet(), {}, Findings);
	// Also if the layout failed: a changed definition is then the likely cause.
	FRailwayFindings Difference; // repeats findings about the paths that are known already
	const bool bCompared = CompareWithDefinition(Turnout, *Definition, Difference).IsSet();
	if (!bCompared)
		Findings.Add(ERailwayCheckKind::NotChecked, TEXT("NotCompared"), TEXT("Definition"), FString::Printf(TEXT("The saved paths could not be compared with the present values of the definition %s."), *Definition->GetName()));
	for (const auto& F : Difference.Items)
	{
		const bool bKnown = Findings.Items.ContainsByPredicate([&F](const auto& Other) { return Other.Code == F.Code && Other.Message.ToString() == F.Message.ToString(); });
		if (!bKnown && (F.Code == TEXT("DefinitionChanged") || F.Code == TEXT("GaugeDiffers") || (!bCompared && F.Kind <= ERailwayCheckKind::Unsupported))) Findings.Items.Add(F);
	}
}
}
