#include "RailwayTurnoutDefinition.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Serialization/CustomVersion.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#include "Misc/PackageName.h"
#endif

namespace
{
// Own GUID, see FRailwayTrackConstructionsVersion: older builds of the SDK open the file with a warning instead of refusing it.
struct FRailwayTurnoutDefinitionVersion
{
	static inline const FGuid Guid{0x2f6d81c4, 0x5b0e4937, 0xa8c17e52, 0x90d43b6f};
	static constexpr int32 SchemaTwo = 2;
};
FCustomVersionRegistration RegisterTurnoutDefinitionVersion(FRailwayTurnoutDefinitionVersion::Guid,
	FRailwayTurnoutDefinitionVersion::SchemaTwo, TEXT("RailwayTurnoutDefinition"));

/** Fills the findings with whole sentences. The names of the fields are those that the asset window shows. */
struct FTurnoutChecks
{
	using EKind = ERailwayCheckKind;
	FRailwayFindings& Out;

	void Invalid(FName Code, const FString& Field, const TCHAR* Text) const { Out.Add(EKind::Invalid, Code, Field, Field + TEXT(" ") + Text); }

	bool Finite(const FString& Field, double Value) const
	{
		if (FMath::IsFinite(Value)) return true;
		Invalid(TEXT("NonFinite"), Field, TEXT("must be a finite number."));
		return false;
	}
	/** Required, larger than 0. */
	void Positive(const FString& Field, double Value) const
	{
		if (!Finite(Field, Value)) return;
		if (Value == 0) Invalid(TEXT("NotSet"), Field, TEXT("is not set."));
		else if (Value < 0) Invalid(TEXT("Negative"), Field, TEXT("must be larger than 0."));
	}
	/** Required, 0 is a real value, -1 means not set. */
	void Length(const FString& Field, double Value) const
	{
		if (!Finite(Field, Value)) return;
		if (Value == -1) Invalid(TEXT("NotSet"), Field, TEXT("is not set. 0 is allowed."));
		else if (Value < 0) Invalid(TEXT("Negative"), Field, TEXT("must not be negative."));
	}
	/** Optional, 0 means not used. */
	void Optional(const FString& Field, double Value) const
	{
		if (Finite(Field, Value) && Value < 0) Invalid(TEXT("Negative"), Field, TEXT("must not be negative."));
	}
	template<class T>
	void Known(const TCHAR* Field, T Value, T Last) const
	{
		if (Value > Last) Out.Add(EKind::Unsupported, TEXT("UnknownValue"), Field, FString(Field) + TEXT(" has a value that this version of the SDK does not know. The asset was probably saved by a newer one."));
	}
	void CheckRail(const FString& Field, const FRailwayCheckRailShape& Rail) const
	{
		Length(Field + TEXT(".LengthBeforeMeters"), Rail.LengthBeforeMeters);
		Length(Field + TEXT(".LengthAfterMeters"), Rail.LengthAfterMeters);
		Length(Field + TEXT(".FlareLengthMeters"), Rail.FlareLengthMeters);
		Length(Field + TEXT(".FlareWidthMeters"), Rail.FlareWidthMeters);
	}
};
}

#if WITH_EDITOR
void AddRailwayNotes(const FRailwayFindings& Findings, FDataValidationContext& Context)
{
	for (const auto& F : Findings.Items)
	{
		if (F.Kind == ERailwayCheckKind::Warning) Context.AddWarning(F.Message);
		else if (F.Kind == ERailwayCheckKind::Information) Context.AddMessage(EMessageSeverity::Info, F.Message);
		else if (F.Kind == ERailwayCheckKind::NotChecked)
			Context.AddMessage(EMessageSeverity::Info, FText::Format(NSLOCTEXT("Railway", "NotCheckedPrefix", "Not checked: {0}"), F.Message));
	}
}
#endif

URailwayTurnoutDefinition::URailwayTurnoutDefinition()
{
	SchemaVersion = 2;
}

void URailwayTurnoutDefinition::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FRailwayTurnoutDefinitionVersion::Guid);
	if (Ar.IsLoading() && Ar.IsPersistent()) bReadFromFile = !(Ar.GetPortFlags() & PPF_Duplicate);
#if WITH_EDITOR
	// SchemaVersion must be on disk although it equals the default, see URailwayRouteDefinition.
	if (Ar.IsSaving() && Ar.IsPersistent() && !Ar.IsCooking() && !Ar.IsTransacting() && Ar.DoDelta())
	{
		Ar.ArNoDelta = true;
		Super::Serialize(Ar);
		Ar.ArNoDelta = false;
		return;
	}
#endif
	Super::Serialize(Ar);
}

void URailwayTurnoutDefinition::PostLoad()
{
	Super::PostLoad();
	// Not by SchemaVersion: a file of schema 1 does not contain it, because it was equal to the default.
	// A copy made in memory is migrated already, although its package may still name the version of the old file.
	if (bReadFromFile && GetLinkerCustomVersion(FRailwayTurnoutDefinitionVersion::Guid) < FRailwayTurnoutDefinitionVersion::SchemaTwo) MigrateSchemaOne();
}

void URailwayTurnoutDefinition::MigrateSchemaOne()
{
	// Radius and angle kept name and meaning. The other two are only remembered: nobody can say from where to where the length
	// counted. All further values stay "not set" and are reported as missing. The file changes only when the user saves.
	LegacyLengthMeters = LengthMeters_DEPRECATED;
	LegacyTypeText = TurnoutType_DEPRECATED.IsNone() ? FString() : TurnoutType_DEPRECATED.ToString();
	LengthMeters_DEPRECATED = 0;
	TurnoutType_DEPRECATED = NAME_None;
	// Schema 1 did not state where its values came from. "Synthetic" would be a claim, so the user has to answer it.
	Provenance.bSynthetic = false;
	SchemaVersion = 2;
}

void URailwayTurnoutDefinition::Check(FRailwayFindings& Findings) const
{
	using EKind = ERailwayCheckKind;
	const FTurnoutChecks C{Findings};

	C.Known(TEXT("Kind"), Kind, ERailwayTurnoutKind::Simple);
	C.Positive(TEXT("GaugeMeters"), GaugeMeters);
	C.Length(TEXT("LeadLengthMeters"), LeadLengthMeters);
	C.Positive(TEXT("RadiusMeters"), RadiusMeters);
	C.Positive(TEXT("AngleRadians"), AngleRadians);
	if (AngleRadians >= UE_DOUBLE_HALF_PI && FMath::IsFinite(AngleRadians)) C.Invalid(TEXT("OutOfRange"), TEXT("AngleRadians"), TEXT("must be smaller than a right angle."));
	C.Positive(TEXT("ThroughLengthMeters"), ThroughLengthMeters);
	C.Length(TEXT("DivergingLegMeters"), DivergingLegMeters);

	C.Optional(TEXT("HeadWidthMeters"), HeadWidthMeters);
	C.Positive(TEXT("BladeLengthMeters"), BladeLengthMeters);
	C.Known(TEXT("HeelType"), HeelType, ERailwayBladeHeel::Pivoted);
	if (HeelType == ERailwayBladeHeel::Flexible) C.Positive(TEXT("HeelLengthMeters"), HeelLengthMeters);
	else C.Optional(TEXT("HeelLengthMeters"), HeelLengthMeters);
	C.Positive(TEXT("TipThicknessMeters"), TipThicknessMeters);
	C.Positive(TEXT("ThrowMeters"), ThrowMeters);
	C.Positive(TEXT("BladeFlangewayMeters"), BladeFlangewayMeters);
	C.Known(TEXT("FrogType"), FrogType, ERailwayFrogType::Fixed);
	C.Positive(TEXT("FrogBluntWidthMeters"), FrogBluntWidthMeters);
	C.Positive(TEXT("FrogFlangewayMeters"), FrogFlangewayMeters);
	C.Positive(TEXT("CheckFlangewayMeters"), CheckFlangewayMeters);
	C.Positive(TEXT("FlangewayDepthMeters"), FlangewayDepthMeters);
	C.Length(TEXT("WingRail.LengthAfterMeters"), WingRail.LengthAfterMeters);
	C.Length(TEXT("WingRail.FlareLengthMeters"), WingRail.FlareLengthMeters);
	C.Length(TEXT("WingRail.FlareWidthMeters"), WingRail.FlareWidthMeters);
	C.CheckRail(TEXT("CheckRailThrough"), CheckRailThrough);
	C.CheckRail(TEXT("CheckRailDiverging"), CheckRailDiverging);

	C.Optional(TEXT("BladeTopDrop.DepthMeters"), BladeTopDrop.DepthMeters);
	C.Optional(TEXT("BladeTopDrop.LengthMeters"), BladeTopDrop.LengthMeters);
	C.Optional(TEXT("FrogPointDrop.DepthMeters"), FrogPointDrop.DepthMeters);
	C.Optional(TEXT("FrogPointDrop.LengthMeters"), FrogPointDrop.LengthMeters);
	C.Finite(TEXT("CheckRailRaiseMeters"), CheckRailRaiseMeters);
	C.Optional(TEXT("HeelJointMeters"), HeelJointMeters);

	C.Known(TEXT("TimberMode"), TimberMode, ERailwayTurnoutTimberMode::List);
	C.Known(TEXT("TimberAngle"), TimberAngle, ERailwayTurnoutTimberAngle::Bisecting);
	C.Optional(TEXT("TimberSpacingMeters"), TimberSpacingMeters);
	if (TimberMode == ERailwayTurnoutTimberMode::Generated)
	{
		C.Positive(TEXT("TimberOverhangMeters"), TimberOverhangMeters);
		if (TimberSpacingMeters == 0 && !Construction.IsNull())
			Findings.Add(EKind::Information, TEXT("Derived"), TEXT("TimberSpacingMeters"), TEXT("TimberSpacingMeters is 0, so the spacing of the construction is used."));
		else if (TimberSpacingMeters == 0)
			Findings.Add(EKind::Warning, TEXT("NoSleepers"), TEXT("TimberSpacingMeters"), TEXT("TimberSpacingMeters is 0 and there is no construction that has a spacing, so no sleepers can be placed."));
	}
	else
	{
		C.Optional(TEXT("TimberOverhangMeters"), TimberOverhangMeters);
		if (Timbers.IsEmpty()) C.Invalid(TEXT("NotSet"), TEXT("Timbers"), TEXT("must contain the sleepers, because TimberMode is List."));
	}
	for (int32 I = 0; I < Timbers.Num(); ++I)
	{
		const auto& T = Timbers[I];
		const FString Field = FString::Printf(TEXT("Timbers[%d]."), I);
		C.Finite(Field + TEXT("StationMeters"), T.StationMeters);
		C.Finite(Field + TEXT("OffsetMeters"), T.OffsetMeters);
		if (C.Finite(Field + TEXT("AngleRadians"), T.AngleRadians) && FMath::Abs(T.AngleRadians) >= UE_DOUBLE_HALF_PI)
			C.Invalid(TEXT("OutOfRange"), Field + TEXT("AngleRadians"), TEXT("must be between minus and plus a right angle."));
		C.Positive(Field + TEXT("LengthMeters"), T.LengthMeters);
		C.Positive(Field + TEXT("WidthMeters"), T.WidthMeters);
		C.Positive(Field + TEXT("HeightMeters"), T.HeightMeters);
	}
	C.Known(TEXT("LongTimbers.Source"), LongTimbers.Source, ERailwayLongTimberSource::Imported);
	C.Optional(TEXT("LongTimbers.LengthToleranceMeters"), LongTimbers.LengthToleranceMeters);
	if (LongTimbers.Source == ERailwayLongTimberSource::Scaled)
	{
		C.Positive(TEXT("LongTimbers.LargestScale"), LongTimbers.LargestScale);
		if (LongTimbers.LargestScale > 0 && LongTimbers.LargestScale < 1) C.Invalid(TEXT("OutOfRange"), TEXT("LongTimbers.LargestScale"), TEXT("must be at least 1."));
	}
	else C.Optional(TEXT("LongTimbers.LargestScale"), LongTimbers.LargestScale);
	if (LongTimbers.Source == ERailwayLongTimberSource::Imported && LongTimbers.Sleepers.IsEmpty())
		C.Invalid(TEXT("NotSet"), TEXT("LongTimbers.Sleepers"), TEXT("must contain at least one sleeper, because its source is Imported."));
	for (int32 I = 0; I < LongTimbers.Sleepers.Num(); ++I)
		if (LongTimbers.Sleepers[I].IsNull()) C.Invalid(TEXT("NotSet"), FString::Printf(TEXT("LongTimbers.Sleepers[%d]"), I), TEXT("requires an asset."));
	C.Optional(TEXT("MinClipSpaceMeters"), MinClipSpaceMeters);

	C.Known(TEXT("Drive.Type"), Drive.Type, ERailwayTurnoutDriveType::Electric);
	C.Known(TEXT("Drive.Side"), Drive.Side, ERailwayTurnoutDriveSide::OppositeSide);
	C.Finite(TEXT("Drive.StationMeters"), Drive.StationMeters);
	C.Finite(TEXT("Drive.OffsetMeters"), Drive.OffsetMeters);
	for (int32 I = 0; I < Drive.FurtherRodStationsMeters.Num(); ++I) C.Finite(FString::Printf(TEXT("Drive.FurtherRodStationsMeters[%d]"), I), Drive.FurtherRodStationsMeters[I]);
	if (Drive.Type == ERailwayTurnoutDriveType::None) C.Optional(TEXT("Drive.MovementSeconds"), Drive.MovementSeconds);
	else C.Positive(TEXT("Drive.MovementSeconds"), Drive.MovementSeconds);

	TSet<FName> Components;
	for (int32 I = 0; I < Meshes.Num(); ++I)
	{
		const auto& M = Meshes[I];
		const FString Field = FString::Printf(TEXT("Meshes[%d]."), I);
		bool bTwice = false;
		Components.Add(M.Component, &bTwice);
		if (M.Component.IsNone()) C.Invalid(TEXT("NotSet"), Field + TEXT("Component"), TEXT("must name the part."));
		else if (bTwice) C.Invalid(TEXT("UsedTwice"), Field + TEXT("Component"), TEXT("is used twice."));
		if (M.Mesh.IsNull()) C.Invalid(TEXT("NotSet"), Field + TEXT("Mesh"), TEXT("requires an asset."));
		if (M.AnchorOffsetMeters.ContainsNaN()) C.Invalid(TEXT("NonFinite"), Field + TEXT("AnchorOffsetMeters"), TEXT("must be finite."));
		if (M.AssetToTrackRotation.ContainsNaN()) C.Invalid(TEXT("NonFinite"), Field + TEXT("AssetToTrackRotation"), TEXT("must be finite."));
		const TPair<const TCHAR*, double> Declared[] = {{TEXT("DeclaredGaugeMeters"), M.DeclaredGaugeMeters}, {TEXT("DeclaredAngleRadians"), M.DeclaredAngleRadians},
			{TEXT("DeclaredFlangewayMeters"), M.DeclaredFlangewayMeters}, {TEXT("DeclaredLengthMeters"), M.DeclaredLengthMeters}, {TEXT("DeclaredTipStationMeters"), M.DeclaredTipStationMeters},
			{TEXT("DeclaredEndThroughMeters"), M.DeclaredEndThroughMeters}, {TEXT("DeclaredEndDivergingMeters"), M.DeclaredEndDivergingMeters}};
		bool bAny = false;
		for (const auto& [Name, Value] : Declared)
		{
			C.Optional(Field + Name, Value);
			bAny |= Value != 0;
		}
		// Comparing belongs to the builds that show parts. Until then it must not look as if it had been done.
		Findings.Add(EKind::NotChecked, TEXT("MeshDimensions"), Field + TEXT("Mesh"), bAny
			? Field + TEXT("Mesh: the declared dimensions are not compared with the turnout by this version of the SDK.")
			: Field + TEXT("Mesh: no dimensions are declared, so the model cannot be compared with the turnout."));
	}
	for (const auto& [Slot, Material] : Materials)
		if (Slot.IsNone()) C.Invalid(TEXT("NotSet"), TEXT("Materials"), TEXT("contains an entry without the name of a slot."));

	if (!Provenance.bSynthetic && Provenance.Source.TrimStartAndEnd().IsEmpty()) C.Invalid(TEXT("NoSource"), TEXT("Provenance.Source"), TEXT("is required for values that are not synthetic."));
	if (!Provenance.bSynthetic && Provenance.License.TrimStartAndEnd().IsEmpty()) C.Invalid(TEXT("NoSource"), TEXT("Provenance.License"), TEXT("is required for values that are not synthetic."));

	if (Construction.IsNull()) Findings.Add(EKind::Warning, TEXT("NoConstruction"), TEXT("Construction"), TEXT("Construction is not set. The turnout is shown with simple rails."));
	if (HeadWidthMeters == 0) Findings.Add(EKind::Information, TEXT("Derived"), TEXT("HeadWidthMeters"), TEXT("HeadWidthMeters is 0, so the width of the rail profile is used."));
	if (LegacyLengthMeters != 0 || !LegacyTypeText.IsEmpty())
		Findings.Add(EKind::Information, TEXT("Legacy"), TEXT("LegacyLengthMeters"), FString::Printf(TEXT("This turnout was made with schema 1: type '%s', length %.17g m. The old format did not say where the length starts and ends, so it is only shown and not used."), *LegacyTypeText, LegacyLengthMeters));
}

void URailwayTurnoutDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FRailwayFindings Findings;
	Check(Findings);
	for (const auto& F : Findings.Items)
		if (F.Kind <= ERailwayCheckKind::Unsupported) Errors.Add(F.Message);
}

#if WITH_EDITOR
EDataValidationResult URailwayTurnoutDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	FRailwayFindings Findings;
	Check(Findings);
	AddRailwayNotes(Findings, Context);

	const auto Target = [&](const auto& Reference, const FString& Field)
	{
		if (Reference.IsNull() || Reference.IsValid() || (FPackageName::DoesPackageExist(Reference.ToSoftObjectPath().GetLongPackageName()) && Reference.LoadSynchronous())) return;
		Context.AddError(FText::FromString(FString::Printf(TEXT("%s cannot resolve %s."), *Field, *Reference.ToString())));
		Result = EDataValidationResult::Invalid;
	};
	Target(Construction, TEXT("Construction"));
	Target(RailProfile, TEXT("RailProfile"));
	Target(BladeProfile, TEXT("BladeProfile"));
	Target(CheckRailProfile, TEXT("CheckRailProfile"));
	Target(SlidePlate, TEXT("SlidePlate"));
	Target(FrogPlate, TEXT("FrogPlate"));
	Target(CheckRailChair, TEXT("CheckRailChair"));
	Target(CommonPlate, TEXT("CommonPlate"));
	Target(Trackbed, TEXT("Trackbed"));
	Target(Drive.Mesh, TEXT("Drive.Mesh"));
	for (int32 I = 0; I < Timbers.Num(); ++I) Target(Timbers[I].Sleeper, FString::Printf(TEXT("Timbers[%d].Sleeper"), I));
	for (int32 I = 0; I < LongTimbers.Sleepers.Num(); ++I) Target(LongTimbers.Sleepers[I], FString::Printf(TEXT("LongTimbers.Sleepers[%d]"), I));
	for (int32 I = 0; I < Meshes.Num(); ++I)
	{
		Target(Meshes[I].Mesh, FString::Printf(TEXT("Meshes[%d].Mesh"), I));
		Target(Meshes[I].LeftHandMesh, FString::Printf(TEXT("Meshes[%d].LeftHandMesh"), I));
	}
	for (const auto& [Slot, Material] : Materials) Target(Material, TEXT("Materials.") + Slot.ToString());
	if (const auto* Look = Construction.Get(); Look && GaugeMeters > 0 && !Look->AcceptsGauge(GaugeMeters))
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("Construction is made for a gauge of %g m, but GaugeMeters is %g m."), Look->NominalGaugeMeters, GaugeMeters)));
		Result = EDataValidationResult::Invalid;
	}
	return Result;
}
#endif
