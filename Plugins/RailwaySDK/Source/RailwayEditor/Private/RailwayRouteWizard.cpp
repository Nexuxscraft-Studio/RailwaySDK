#include "RailwayRouteWizard.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CrsCatalog.h"
#include "Engine/AssetManagerSettings.h"
#include "Engine/Level.h"
#include "FileHelpers.h"
#include "GeoCore/RouteFrame.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "RailwayDefinitions.h"

#define LOCTEXT_NAMESPACE "RailwayRouteWizard"

namespace
{
constexpr int32 MaxIdLength = 48;
constexpr double MaxGeoidDistanceMeters = 120; // geoid and ellipsoid differ by at most about 107 m on Earth
constexpr double MaxWorldOffsetMeters = 1.e6;
constexpr int32 MaxPathLength = 260; // Windows limit; longer paths may work here, but not for colleagues or packaging

bool IsId(const FString& Text)
{
	if (Text.IsEmpty() || Text.Len() > MaxIdLength || !((Text[0] >= 'A' && Text[0] <= 'Z') || (Text[0] >= 'a' && Text[0] <= 'z'))) return false;
	for (const TCHAR C : Text)
		if (!((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_')) return false;
	return true;
}

/** True if something with this package name exists on disk or only in memory. */
bool IsPackageTaken(const FString& Package)
{
	return FPackageName::DoesPackageExist(Package) || FindPackage(nullptr, *Package);
}

FString DefaultFolder(const FString& Id) { return Id.IsEmpty() ? FString() : TEXT("/Game/Railway/Routes/") + Id; }
FString DefaultLevel(const FString& Id) { return Id.IsEmpty() ? FString() : TEXT("L_") + Id; }

FText Meters(double Value) { return FText::FromString(FString::Printf(TEXT("%.10g m"), Value)); }

/** Existing asset of the class with this ID; empty if there is none. */
FString FindDefinition(const UClass* Class, FName Id)
{
	FARFilter Filter;
	Filter.ClassPaths.Add(Class->GetClassPathName());
	Filter.TagsAndValues.Add(GET_MEMBER_NAME_CHECKED(URailwayDefinition, DefinitionId), Id.ToString());
	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssets(Filter, Assets);
	for (const auto& Asset : Assets) // the registry may still list files that were deleted outside the editor
		if (IsPackageTaken(Asset.PackageName.ToString())) return Asset.PackageName.ToString();
	return {};
}

struct FChecker
{
	const FRailwayRouteDraft& Draft;
	ERailwayWizardPage Page;
	TArray<FRailwayWizardIssue>& Issues;

	void Add(ERailwayIssueSeverity Severity, FName Code, FName Field, const FText& What, const FText& Fix) const
	{
		FRailwayWizardIssue Issue;
		Issue.Severity = Severity;
		Issue.Code = Code;
		Issue.What = What;
		Issue.Fix = Fix;
		Issue.Page = Page;
		Issue.Field = Field;
		Issues.Add(MoveTemp(Issue));
	}
	void Error(FName Code, FName Field, const FText& What, const FText& Fix) const { Add(ERailwayIssueSeverity::Error, Code, Field, What, Fix); }
	void Warn(FName Code, FName Field, const FText& What, const FText& Fix) const { Add(ERailwayIssueSeverity::Warning, Code, Field, What, Fix); }
	void Note(FName Code, FName Field, const FText& What, const FText& Fix) const { Add(ERailwayIssueSeverity::Info, Code, Field, What, Fix); }

	bool Number(const FString& Text, FName Field, const FText& Label, const FText& Example, double& Out) const
	{
		if (Text.TrimStartAndEnd().IsEmpty())
		{
			Error(TEXT("Number.Missing"), Field, FText::Format(LOCTEXT("NumberMissing", "{0} is missing."), Label), FText::Format(LOCTEXT("NumberMissingFix", "Enter a number, for example {0}."), Example));
			return false;
		}
		if (RailwayWizard::ParseNumber(Text, Out)) return true;
		Error(TEXT("Number.Invalid"), Field, FText::Format(LOCTEXT("NumberInvalid", "{0} is not a number."), Label),
			Text.Contains(TEXT(",")) ? FText::Format(LOCTEXT("NumberComma", "Use a point as decimal separator and no thousands separator, for example {0}."), Example)
				: FText::Format(LOCTEXT("NumberFix", "Use only digits, sign and decimal point, for example {0}. Leave out the unit."), Example));
		return false;
	}

	void General() const
	{
		if (Draft.Name.TrimStartAndEnd().IsEmpty())
			Error(TEXT("Route.NameMissing"), TEXT("Name"), LOCTEXT("NameMissing", "The route has no name."), LOCTEXT("NameMissingFix", "Enter the name that users will see."));
		if (!IsId(Draft.RouteId))
			Error(TEXT("Route.IdInvalid"), TEXT("RouteId"), Draft.RouteId.IsEmpty() ? LOCTEXT("IdMissing", "The route ID is missing.") : LOCTEXT("IdInvalid", "The route ID is not valid."),
				FText::Format(LOCTEXT("IdFix", "Start with a letter and use only the letters A to Z, digits and underscore, at most {0} characters."), MaxIdLength));
		else if (IAssetRegistry::GetChecked().IsLoadingAssets())
			Error(TEXT("Project.Loading"), TEXT("RouteId"), LOCTEXT("Loading", "The editor is still reading the project, so existing routes are not all known yet."), LOCTEXT("LoadingFix", "Wait a moment. The check runs again by itself."));
		else
		{
			const TPair<const UClass*, FName> Definitions[] = {{URailwayRouteDefinition::StaticClass(), FName(Draft.RouteId)},
				{URailwayGeoDefinition::StaticClass(), RailwayWizard::GeoId(Draft)}, {URailwayTerrainDefinition::StaticClass(), RailwayWizard::TerrainId(Draft)},
				{URailwayGeoSourceDefinition::StaticClass(), FRailwayGeodataImport::ReferenceId(FName(Draft.RouteId))}};
			for (const auto& Entry : Definitions)
				if (const FString Other = FindDefinition(Entry.Key, Entry.Value); !Other.IsEmpty())
				{
					Error(TEXT("Route.IdUsed"), TEXT("RouteId"), FText::Format(LOCTEXT("IdUsed", "The ID '{0}' is already used by {1}."), FText::FromName(Entry.Value), FText::FromString(Other)),
						LOCTEXT("IdUsedFix", "Choose another route ID, or open the existing route."));
					break;
				}
			if (!Draft.Geodata.IsEmpty() && !FRailwayGeodataImport::FindManifests(FName(Draft.RouteId)).IsEmpty())
				Error(TEXT("Route.ManifestLeft"), TEXT("RouteId"), FText::Format(LOCTEXT("ManifestLeft", "There is still a corridor manifest of a route with the ID '{0}'."), FText::FromString(Draft.RouteId)), LOCTEXT("ManifestLeftFix", "Choose another route ID, or delete the old manifest."));
		}

		if (Draft.Gauge == ERailwayDraftGauge::NotChosen)
			Error(TEXT("Gauge.Missing"), TEXT("Gauge"), LOCTEXT("GaugeMissing", "The default gauge is not chosen."), LOCTEXT("GaugeMissingFix", "Choose the gauge that most new tracks of this route will have. Single tracks can have another gauge."));
		else if (double Millimeters = 0; Draft.Gauge == ERailwayDraftGauge::Custom && Number(Draft.CustomGauge, TEXT("CustomGauge"), LOCTEXT("GaugeLabel", "The gauge"), INVTEXT("760"), Millimeters)
			&& (Millimeters < URailwayRouteDefinition::MinGaugeMeters * 1000 || Millimeters > URailwayRouteDefinition::MaxGaugeMeters * 1000))
			Error(TEXT("Gauge.Range"), TEXT("CustomGauge"), LOCTEXT("GaugeRange", "The gauge is outside the possible range."), LOCTEXT("GaugeRangeFix", "Enter millimetres between 100 and 3000, for example 760."));

		FText Why;
		if (Draft.Folder.EndsWith(TEXT("/")) || !Draft.Folder.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(Draft.Folder, false, &Why))
			Error(TEXT("Folder.Invalid"), TEXT("Folder"), LOCTEXT("FolderInvalid", "The target folder is not valid."),
				LOCTEXT("FolderFix", "Use a content folder of this project such as /Game/Railway/Routes/MyRoute, without spaces, special characters or a slash at the end."));
		else if (IsId(Draft.RouteId))
		{
			TArray<FString> Packages = RailwayWizard::AssetPackages(Draft);
			Packages.Append(RailwayWizard::GeodataPackages(Draft));
			for (const FString& Package : Packages)
			{
				if (IsPackageTaken(Package))
					Error(TEXT("Asset.Exists"), TEXT("Folder"), FText::Format(LOCTEXT("AssetExists", "{0} already exists. It will not be overwritten."), FText::FromString(Package)),
						LOCTEXT("AssetExistsFix", "Choose another folder or another route ID."));
				CheckPath(Package, false, TEXT("Folder"));
			}
			const auto* Scan = GetDefault<UAssetManagerSettings>()->PrimaryAssetTypesToScan.FindByPredicate([](const FPrimaryAssetTypeInfo& Type) { return Type.PrimaryAssetType == TEXT("RailwayRouteDefinition"); });
			if (Scan && !Scan->GetDirectories().ContainsByPredicate([this](const FDirectoryPath& Path) { return (Draft.Folder + TEXT("/")).StartsWith(Path.Path + TEXT("/")); }))
				Warn(TEXT("Folder.NotScanned"), TEXT("Folder"), LOCTEXT("FolderNotScanned", "The project does not search this folder for routes. The route works in the editor, but a packaged game would not find it."),
					LOCTEXT("FolderNotScannedFix", "Use a folder below /Game/Railway, or add the folder in Project Settings > Asset Manager."));
		}
	}

	void CheckPath(const FString& Package, bool bMap, FName Field) const
	{
		FText Why;
		const FString File = FPaths::ConvertRelativePathToFull(RailwayWizard::PackageFile(Package, bMap));
		const int32 Suffix = bMap ? 0 : 37; // the atomic writer adds a GUID and ".tmp" while it saves
		if (!FFileHelper::IsFilenameValidForSaving(File, Why) || File.Len() + Suffix >= MaxPathLength)
			Error(TEXT("Path.Invalid"), Field, FText::Format(LOCTEXT("PathInvalid", "A file for {0} cannot be saved: the path is too long or contains a reserved name."), FText::FromString(Package)),
				LOCTEXT("PathInvalidFix", "Use a shorter folder or name."));
	}

	void Origin() const
	{
		double Heading = 0;
		if (Number(Draft.Heading, TEXT("Heading"), LOCTEXT("Heading", "Direction"), INVTEXT("90"), Heading) && (Heading < 0 || Heading >= 360))
			Error(TEXT("Origin.Heading"), TEXT("Heading"), LOCTEXT("HeadingRange", "The direction must be at least 0 and less than 360 degrees."), LOCTEXT("HeadingFix", "0 is north, 90 is east. Keep 0 if you are not sure."));
		if (!Draft.bGeographic)
		{
			Note(TEXT("Origin.Local"), NAME_None, LOCTEXT("Local", "This route has no place on Earth. Coordinates and geodata cannot be used with it."),
				LOCTEXT("LocalFix", "For a real route, choose 'Real place' on the page General. This cannot be changed after creation."));
			return;
		}

		double Lat = 0, Lon = 0, Height = 0;
		const bool bLat = Number(Draft.Latitude, TEXT("Latitude"), LOCTEXT("Latitude", "Latitude"), INVTEXT("51.730031"), Lat);
		const bool bLon = Number(Draft.Longitude, TEXT("Longitude"), LOCTEXT("Longitude", "Longitude"), INVTEXT("11.149353"), Lon);
		const bool bHeight = Number(Draft.Height, TEXT("Height"), LOCTEXT("Height", "Height"), INVTEXT("204.5"), Height);
		const auto Systems = RailwayWizard::Systems(Draft);
		CheckPosition(bLat ? &Lat : nullptr, bLon ? &Lon : nullptr, Height, Systems);

		if (bHeight && (Height < -500 || Height > 9000))
			Warn(TEXT("Origin.HeightUnusual"), TEXT("Height"), LOCTEXT("HeightUnusual", "This height is unusual for a place on land."), LOCTEXT("HeightUnusualFix", "Check the number and its unit. The wizard expects metres."));
		if (Draft.HeightSource == ERailwayDraftHeightSource::NotChosen)
			Error(TEXT("Origin.HeightSource"), TEXT("HeightSource"), LOCTEXT("HeightSourceMissing", "It is not stated where the height comes from."), LOCTEXT("HeightSourceFix", "Choose the source. If you are not sure, choose 'Estimated or height system unknown'."));
		else if (Draft.HeightSource == ERailwayDraftHeightSource::Estimate)
			Warn(TEXT("Origin.HeightEstimated"), TEXT("HeightSource"), FText::Format(LOCTEXT("HeightEstimated", "The height is only estimated. It will be used as a height in the system EPSG:{0}, so imported terrain may lie above or below the origin."), Systems.Vertical.IsEmpty() ? INVTEXT("-") : FText::FromString(Systems.Vertical)),
				LOCTEXT("HeightEstimatedFix", "You can continue. For a final route, find an official height first, because the origin is locked after creation."));
		if (Draft.bGroundScale) GroundScale(bLat ? &Lat : nullptr, bHeight ? &Height : nullptr, Systems.Geographic);
	}

	void CheckPosition(const double* Lat, const double* Lon, double Height, const FRailwayDraftSystems& Systems) const
	{
		using namespace Railway::Geo;
		const bool bLatRange = Lat && FMath::Abs(*Lat) <= 90, bLonRange = Lon && FMath::Abs(*Lon) <= 180;
		if (Lat && !bLatRange) Error(TEXT("Origin.Latitude"), TEXT("Latitude"), LOCTEXT("LatRange", "The latitude must be between -90 and 90 degrees."), LOCTEXT("LatFix", "Enter decimal degrees, north is positive. Metre values such as UTM coordinates do not belong here."));
		if (Lon && !bLonRange) Error(TEXT("Origin.Longitude"), TEXT("Longitude"), LOCTEXT("LonRange", "The longitude must be between -180 and 180 degrees."), LOCTEXT("LonFix", "Enter decimal degrees, east is positive. Metre values such as UTM coordinates do not belong here."));
		const bool bSwapped = bLatRange && bLonRange && FMath::Abs(*Lon) <= 90 && !SuggestCrs(*Lat, *Lon) && SuggestCrs(*Lon, *Lat);
		const FText SwapHint = LOCTEXT("Swapped", "Latitude and longitude seem to be swapped. Exchange the two values if the route is in Germany.");
		if (Draft.bUsePreset)
		{
			if (!bLatRange || !bLonRange) return;
			if (Systems.Name.IsEmpty())
			{
				Error(TEXT("Crs.NoPreset"), bSwapped ? TEXT("Latitude") : TEXT("bUsePreset"), LOCTEXT("NoPreset", "There is no reviewed coordinate preset for this position. Presets exist only for Germany so far."),
					bSwapped ? SwapHint : LOCTEXT("NoPresetFix", "Check the position. If it is right, choose 'Set coordinate systems myself' and enter the official systems of that country."));
				return;
			}
			Note(TEXT("Crs.PresetArea"), TEXT("Systems"), LOCTEXT("PresetArea", "The official systems of Germany were chosen. They are right only for a place in Germany; the check cannot see the exact border."),
				LOCTEXT("PresetAreaFix", "Is the place in a neighbouring country? Then open 'Advanced' and set the systems yourself, because heights there have another zero level."));
		}
		if (Systems.Geographic.IsEmpty()) Error(TEXT("Crs.GeographicMissing"), TEXT("GeographicCode"), LOCTEXT("GeographicMissing", "The system of latitude and longitude is missing."), LOCTEXT("GeographicMissingFix", "Enter an EPSG code: 4258 for ETRS89 in Europe or 4326 for WGS 84 (GPS)."));
		if (Systems.Vertical.IsEmpty()) Error(TEXT("Crs.VerticalMissing"), TEXT("VerticalCode"), LOCTEXT("VerticalMissing", "The height system is missing."), LOCTEXT("VerticalMissingFix", "Enter the EPSG code of the height system, for example 7837 for DHHN2016 (NHN) in Germany. Do not guess: height systems differ by up to several metres."));

		for (const EOriginProblem Problem : ValidateOrigin(Lat ? *Lat : NAN, Lon ? *Lon : NAN, Height, Systems.Geographic, Systems.Vertical, Systems.Projected))
			switch (Problem)
			{
			case EOriginProblem::RegistryUnavailable:
				Error(TEXT("Crs.Registry"), NAME_None, LOCTEXT("Registry", "The database of coordinate systems could not be opened."), LOCTEXT("RegistryFix", "Check that the engine plugin GeoReferencing is installed completely, then restart the editor."));
				break;
			case EOriginProblem::GeographicUnknown:
				if (!Systems.Geographic.IsEmpty()) Error(TEXT("Crs.GeographicUnknown"), TEXT("GeographicCode"), FText::Format(LOCTEXT("GeographicUnknown", "EPSG:{0} is not a known system for latitude and longitude."), FText::FromString(Systems.Geographic)), LOCTEXT("GeographicUnknownFix", "Use the search, or enter 4258 (ETRS89) or 4326 (WGS 84)."));
				break;
			case EOriginProblem::GeographicUnsupported:
				Error(TEXT("Crs.GeographicUnsupported"), TEXT("GeographicCode"), FText::Format(LOCTEXT("GeographicUnsupported", "EPSG:{0} is a known system, but routes cannot use it."), FText::FromString(Systems.Geographic)), LOCTEXT("GeographicUnsupportedFix", "Convert the position to ETRS89 (4258) or WGS 84 (4326) first. Do not only change the code, the position would be wrong."));
				break;
			case EOriginProblem::VerticalUnknown:
				if (!Systems.Vertical.IsEmpty()) Error(TEXT("Crs.VerticalUnknown"), TEXT("VerticalCode"), FText::Format(LOCTEXT("VerticalUnknown", "EPSG:{0} is not a known height system."), FText::FromString(Systems.Vertical)), LOCTEXT("VerticalUnknownFix", "Use the search to find the height system of your country."));
				break;
			case EOriginProblem::VerticalNotPhysical:
				Error(TEXT("Crs.VerticalUnsupported"), TEXT("VerticalCode"), FText::Format(LOCTEXT("VerticalUnsupported", "EPSG:{0} cannot be used: the route needs heights above sea level, not above the ellipsoid."), FText::FromString(Systems.Vertical)), LOCTEXT("VerticalUnsupportedFix", "Convert the height to the official height system first and enter that system. GPS devices often show the other kind."));
				break;
			case EOriginProblem::VerticalUnsupported:
				Error(TEXT("Crs.VerticalNotYet"), TEXT("VerticalCode"), FText::Format(LOCTEXT("VerticalNotYet", "The height system EPSG:{0} exists, but this version of the SDK does not support it yet."), FText::FromString(Systems.Vertical)),
					LOCTEXT("VerticalNotYetFix", "Convert the height with an official tool to a supported system, for example EPSG:5621 (EVRF2007, Europe) or EPSG:3855 (EGM2008, worldwide). Do not only change the code, the height would be wrong."));
				break;
			case EOriginProblem::ProjectedUnknown:
				Error(TEXT("Crs.ProjectedUnknown"), TEXT("ProjectedCode"), FText::Format(LOCTEXT("ProjectedUnknown", "EPSG:{0} is not a known map projection."), FText::FromString(Systems.Projected)), LOCTEXT("ProjectedUnknownFix", "Use the search, or leave the field empty. It is only a note about your map data."));
				break;
			case EOriginProblem::ProjectedOtherDatum:
				Error(TEXT("Crs.ProjectedDatum"), TEXT("ProjectedCode"), FText::Format(LOCTEXT("ProjectedDatum", "EPSG:{0} is based on another system than EPSG:{1}."), FText::FromString(Systems.Projected), FText::FromString(Systems.Geographic)), LOCTEXT("ProjectedDatumFix", "Choose a projection of the same system, or leave the field empty."));
				break;
			case EOriginProblem::OutsideGeographicArea:
				Error(TEXT("Crs.OutsideGeographic"), TEXT("Latitude"), FText::Format(LOCTEXT("OutsideGeographic", "The position is outside the area of EPSG:{0}."), FText::FromString(Systems.Geographic)), bSwapped ? SwapHint : LOCTEXT("OutsideGeographicFix", "Check position and sign, or choose a system that covers the place."));
				break;
			case EOriginProblem::OutsideVerticalArea:
				Error(TEXT("Crs.OutsideVertical"), TEXT("VerticalCode"), FText::Format(LOCTEXT("OutsideVertical", "The position is outside the area of the height system EPSG:{0}."), FText::FromString(Systems.Vertical)), LOCTEXT("OutsideVerticalFix", "Check the position, or choose the height system of that country."));
				break;
			case EOriginProblem::OutsideProjectedArea: // allowed: routes near a zone border often use one zone throughout
				Warn(TEXT("Crs.OutsideProjected"), TEXT("ProjectedCode"), FText::Format(LOCTEXT("OutsideProjected", "The position is outside the normal area of the projection EPSG:{0}."), FText::FromString(Systems.Projected)), LOCTEXT("OutsideProjectedFix", "Check the zone. The position itself is not affected."));
				break;
			default: break; // numbers are reported above
			}
	}

	void GroundScale(const double* Lat, const double* Height, const FString& Geographic) const
	{
		double Ellipsoidal = 0;
		const bool bNumber = Number(Draft.EllipsoidalHeight, TEXT("EllipsoidalHeight"), LOCTEXT("EllipsoidalHeight", "Ellipsoidal height"), INVTEXT("249.8"), Ellipsoidal);
		if (Draft.EllipsoidalHeightSource.TrimStartAndEnd().IsEmpty())
			Error(TEXT("Scale.Source"), TEXT("EllipsoidalHeightSource"), LOCTEXT("ScaleSource", "The source of the ellipsoidal height is missing."), LOCTEXT("ScaleSourceFix", "Name the tool or service that converted the height, or switch off the ground scale."));
		if (!bNumber || !Height || !Lat || FMath::Abs(*Lat) > 90) return;
		if (FMath::Abs(Ellipsoidal - *Height) > MaxGeoidDistanceMeters)
			Error(TEXT("Scale.Height"), TEXT("EllipsoidalHeight"), LOCTEXT("ScaleHeight", "The two heights differ more than is possible on Earth."), LOCTEXT("ScaleHeightFix", "Check both numbers. In Germany the ellipsoidal height is about 35 to 50 m larger."));
		else if (Ellipsoidal == *Height)
			Warn(TEXT("Scale.SameHeight"), TEXT("EllipsoidalHeight"), LOCTEXT("ScaleSame", "Both heights are the same. They are usually different, because they have different zero levels."), LOCTEXT("ScaleSameFix", "Make sure that the ellipsoidal height was really converted and not copied."));
	}

	void Reference() const
	{
		if (!Draft.bGeographic) return; // the page says that a synthetic route has no geodata
		if (!Draft.Geodata.Reference.IsSet())
			Note(TEXT("Reference.None"), NAME_None, LOCTEXT("ReferenceNone", "No reference line is chosen. The route can be created without one."), LOCTEXT("ReferenceNoneFix", "Terrain needs a reference line later. Add it at any time with Tools > Railway > Import Geodata."));
		Noted(Draft.ReferenceFiles, !Draft.Geodata.Reference.IsSet());
		Geodata(true);
	}

	void Noted(const TArray<FRailwayDraftFile>& Files, bool bOpen) const
	{
		if (bOpen && !Files.IsEmpty())
			Note(TEXT("Geodata.OldNote"), NAME_None, FText::Format(LOCTEXT("OldNote", "An older version noted these files by name only: {0}."), FText::FromString(FString::JoinBy(Files, TEXT(", "), [](const auto& File) { return File.Name; }))),
				LOCTEXT("OldNoteFix", "Choose them again if you want to import them now."));
	}

	void Geodata(bool bReference) const
	{
		for (const auto& Problem : FRailwayGeodataImport::CheckInputs(Draft.Geodata))
			if (Problem.bReference == bReference && Problem.Code != TEXT("Corridor.Width")) Issues.Add(RailwayWizard::ToIssue(Problem)); // the width is checked above
	}

	void Elevation() const
	{
		double Width = 0;
		if (Number(Draft.CorridorMeters, TEXT("CorridorMeters"), LOCTEXT("Corridor", "Corridor width"), INVTEXT("3000"), Width))
		{
			if (Width <= 0 || Width > 50000)
				Error(TEXT("Terrain.Corridor"), TEXT("CorridorMeters"), LOCTEXT("CorridorRange", "The corridor must be wider than 0 and at most 50000 m on each side."), LOCTEXT("CorridorFix", "3000 m is a good start."));
			else if (Width > 5000)
				Warn(TEXT("Terrain.CorridorLarge"), TEXT("CorridorMeters"), LOCTEXT("CorridorLarge", "A corridor of this width needs much memory, disk space and time."), LOCTEXT("CorridorLargeFix", "Start with 3000 m or less. The value can be changed later."));
		}
		if (Draft.TerrainLevel < 0 || Draft.TerrainLevel > 2)
			Error(TEXT("Terrain.Level"), TEXT("TerrainLevel"), LOCTEXT("LevelInvalid", "The terrain resolution is not valid."), LOCTEXT("LevelInvalidFix", "Choose 1, 4 or 16 m."));
		else if (Draft.TerrainLevel > 0)
			Warn(TEXT("Terrain.LevelLater"), TEXT("TerrainLevel"), LOCTEXT("LevelLater", "The terrain corridor of this version always generates heights every 1 m."), LOCTEXT("LevelLaterFix", "The value is saved for later. Choose 1 m if you want to generate terrain now."));
		if (Draft.bGeographic) Noted(Draft.ElevationFiles, Draft.Geodata.Elevation.IsEmpty());
		if (!Draft.bGeographic && !Draft.Geodata.IsEmpty())
			Error(TEXT("Terrain.NoPlace"), NAME_None, LOCTEXT("NoPlace", "A route without a place on Earth cannot use geodata."), LOCTEXT("NoPlaceFix", "Choose 'Real place' on the page General, or remove the files."));
		Geodata(false);
		FString Why;
		if (RailwayWizard::WantsTerrain(Draft) && !FRailwayTerrainCorridorService::CheckOptions(Draft.Terrain.Options(true), Why))
			Error(TEXT("Terrain.Layout"), TEXT("Layout"), FText::Format(LOCTEXT("LayoutWhat", "The Landscape layout is not usable: {0}"), FText::FromString(Why)), LOCTEXT("LayoutFix", "Use the standard values of the advanced settings."));
	}

	void Level() const
	{
		const TTuple<const FString&, FName, FText> Axes[] = {{Draft.WorldX, TEXT("WorldX"), INVTEXT("X")}, {Draft.WorldY, TEXT("WorldY"), INVTEXT("Y")}, {Draft.WorldZ, TEXT("WorldZ"), INVTEXT("Z")}};
		for (const auto& Axis : Axes)
		{
			double Value = 0;
			if (Number(Axis.Get<0>(), Axis.Get<1>(), FText::Format(LOCTEXT("Axis", "Position {0}"), Axis.Get<2>()), INVTEXT("0"), Value) && FMath::Abs(Value) > MaxWorldOffsetMeters)
				Error(TEXT("Level.Position"), Axis.Get<1>(), LOCTEXT("PositionRange", "The place in the level is too far from its centre."), LOCTEXT("PositionFix", "Keep 0. The geographic position belongs on the page Origin."));
		}
		if (Draft.bNewLevel) NewLevel();
		else ExistingLevel();
	}

	void NewLevel() const
	{
		if (!IsId(Draft.LevelName) && !(Draft.LevelName.Len() > MaxIdLength && Draft.LevelName.Len() <= MaxIdLength + 2 && IsId(Draft.LevelName.Mid(2))))
		{
			Error(TEXT("Level.NameInvalid"), TEXT("LevelName"), Draft.LevelName.IsEmpty() ? LOCTEXT("LevelNameMissing", "The level has no name.") : LOCTEXT("LevelNameInvalid", "The level name is not valid."),
				LOCTEXT("LevelNameFix", "Start with a letter and use only the letters A to Z, digits and underscore, for example L_MyRoute."));
			return;
		}
		if (!FPackageName::IsValidLongPackageName(Draft.Folder)) return; // reported on the page General
		const FString Package = RailwayWizard::LevelPackage(Draft);
		if (RailwayWizard::AssetPackages(Draft).ContainsByPredicate([&Package](const FString& Asset) { return Asset.Equals(Package, ESearchCase::IgnoreCase); }))
			Error(TEXT("Level.NameUsed"), TEXT("LevelName"), LOCTEXT("LevelNameUsed", "The level has the same name as an asset of the route."), LOCTEXT("LevelNameUsedFix", "Choose another level name, for example with L_ in front."));
		else if (IsPackageTaken(Package))
			Error(TEXT("Level.Exists"), TEXT("LevelName"), FText::Format(LOCTEXT("LevelExists", "The level {0} already exists. It will not be overwritten."), FText::FromString(Package)), LOCTEXT("LevelExistsFix", "Choose another name, or choose 'Use an existing level'."));
		else
		{
			TArray<FString> Folders = ULevel::GetExternalActorsPaths(Package);
			Folders.Append(ULevel::GetExternalObjectsPaths(Package));
			for (const FString& Folder : Folders)
			{
				TArray<FString> Files;
				IFileManager::Get().FindFilesRecursive(Files, *FPackageName::LongPackageNameToFilename(Folder), TEXT("*.uasset"), true, false);
				if (Files.IsEmpty()) continue;
				Error(TEXT("Level.Leftovers"), TEXT("LevelName"), FText::Format(LOCTEXT("Leftovers", "There are still {0} files of an older level with this name. They would appear in the new level."), Files.Num()), LOCTEXT("LeftoversFix", "Choose another level name."));
				break;
			}
			// The files of the actors have longer paths than the level itself.
			CheckPath(ULevel::GetExternalActorsPath(Package) / TEXT("0/00/0000000000000000000000"), false, TEXT("LevelName"));
		}
	}

	void ExistingLevel() const
	{
		if (Draft.ExistingLevel.IsEmpty() || !Draft.ExistingLevel.StartsWith(TEXT("/Game/")) || !FPackageName::DoesPackageExist(Draft.ExistingLevel))
		{
			Error(TEXT("Level.Missing"), TEXT("ExistingLevel"), Draft.ExistingLevel.IsEmpty() ? LOCTEXT("LevelNotChosen", "No level is chosen.") : LOCTEXT("LevelMissing", "The chosen level does not exist as a file in this project."),
				LOCTEXT("LevelMissingFix", "Choose a saved level of this project, or let the wizard create a new one."));
			return;
		}
		if (!ULevel::GetIsLevelPartitionedFromPackage(FName(Draft.ExistingLevel)))
		{
			Error(TEXT("Level.NotPartitioned"), TEXT("ExistingLevel"), LOCTEXT("NotPartitioned", "This level does not use World Partition, which routes need for large terrain."), LOCTEXT("NotPartitionedFix", "Choose a World Partition level or let the wizard create one. The wizard does not convert levels."));
			return;
		}
		if (!Draft.bExistingConfirmed)
			Error(TEXT("Level.NotConfirmed"), TEXT("bExistingConfirmed"), LOCTEXT("NotConfirmed", "The change to the existing level is not confirmed."), LOCTEXT("NotConfirmedFix", "Tick the confirmation. The wizard only adds actors: the Railway Route Anchor, and terrain, light and sky if you have chosen them. Everything that is there stays as it is."));
		if (const int32 Anchors = RailwayWizard::CountAnchors(Draft.ExistingLevel); Anchors > 0)
			Warn(TEXT("Level.HasRoute"), TEXT("ExistingLevel"), FText::Format(LOCTEXT("HasRoute", "The level already contains {0} {0}|plural(one=route,other=routes). They will not be changed."), Anchors),
				LOCTEXT("HasRouteFix", "Several routes in one level can overlap. Use a new level if they do not belong together."));
	}

	void Imagery() const
	{
		if (Draft.Imagery != ERailwayDraftImagery::None)
			Note(TEXT("Imagery.Later"), TEXT("Imagery"), LOCTEXT("ImageryLater", "Imagery is not available yet. Your choice is only noted in the draft."), LOCTEXT("ImageryLaterFix", "Nothing to do now. Never enter access tokens in name, description or notes."));
	}
};
}

FText RailwayWizard::PageName(ERailwayWizardPage Page)
{
	switch (Page)
	{
	case ERailwayWizardPage::General: return LOCTEXT("PageGeneral", "General");
	case ERailwayWizardPage::Origin: return LOCTEXT("PageOrigin", "Origin");
	case ERailwayWizardPage::Reference: return LOCTEXT("PageReference", "Reference");
	case ERailwayWizardPage::Elevation: return LOCTEXT("PageElevation", "Elevation");
	case ERailwayWizardPage::Level: return LOCTEXT("PageLevel", "Level");
	case ERailwayWizardPage::Imagery: return LOCTEXT("PageImagery", "Imagery");
	case ERailwayWizardPage::Summary: return LOCTEXT("PageSummary", "Summary");
	case ERailwayWizardPage::Create: return LOCTEXT("PageCreate", "Create");
	default: return {};
	}
}

bool RailwayWizard::ParseNumber(const FString& Text, double& Out)
{
	const FString Number = Text.TrimStartAndEnd();
	int32 Digits = 0, Points = 0;
	for (int32 I = 0; I < Number.Len(); ++I)
	{
		const TCHAR C = Number[I];
		if (C >= '0' && C <= '9') ++Digits;
		else if (C == '.') ++Points;
		else if (I != 0 || (C != '-' && C != '+')) return false;
	}
	if (Digits == 0 || Digits > 30 || Points > 1) return false;
	Out = FCString::Atod(*Number);
	return FMath::IsFinite(Out);
}

FString RailwayWizard::MakeId(const FString& Name)
{
	FString Id;
	bool bGap = false;
	for (const TCHAR C : Name)
	{
		FString Part;
		switch (C)
		{
		case 0xE4: Part = TEXT("ae"); break;
		case 0xF6: Part = TEXT("oe"); break;
		case 0xFC: Part = TEXT("ue"); break;
		case 0xC4: Part = TEXT("Ae"); break;
		case 0xD6: Part = TEXT("Oe"); break;
		case 0xDC: Part = TEXT("Ue"); break;
		case 0xDF: Part = TEXT("ss"); break;
		default:
			if ((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9')) Part.AppendChar(C);
		}
		if (Part.IsEmpty()) { bGap = !Id.IsEmpty(); continue; }
		if (bGap) Id += TEXT("_");
		bGap = false;
		Id += Part;
	}
	if (!Id.IsEmpty() && Id[0] >= '0' && Id[0] <= '9') Id = TEXT("Route_") + Id;
	Id.LeftInline(MaxIdLength);
	while (Id.EndsWith(TEXT("_"))) Id.LeftChopInline(1);
	return Id;
}

double RailwayWizard::GaugeMeters(const FRailwayRouteDraft& Draft)
{
	double Millimeters = 0;
	switch (Draft.Gauge)
	{
	case ERailwayDraftGauge::Mm750: Millimeters = 750; break;
	case ERailwayDraftGauge::Mm900: Millimeters = 900; break;
	case ERailwayDraftGauge::Mm1000: Millimeters = 1000; break;
	case ERailwayDraftGauge::Mm1435: Millimeters = 1435; break;
	case ERailwayDraftGauge::Custom: if (!ParseNumber(Draft.CustomGauge, Millimeters)) Millimeters = 0; break;
	default: break;
	}
	return Millimeters / 1000;
}

void RailwayWizard::SetName(FRailwayRouteDraft& Draft, const FString& Name)
{
	Draft.Name = Name;
	if (Draft.bIdEdited) return;
	SetId(Draft, MakeId(Name));
	Draft.bIdEdited = false;
}

void RailwayWizard::SetId(FRailwayRouteDraft& Draft, const FString& Id)
{
	Draft.RouteId = Id;
	Draft.bIdEdited = true;
	if (!Draft.bFolderEdited) Draft.Folder = DefaultFolder(Id);
	if (!Draft.bLevelEdited) Draft.LevelName = DefaultLevel(Id);
}

FRailwayRouteDraft RailwayWizard::MakeDraft()
{
	FRailwayRouteDraft Draft;
	Draft.Id = FGuid::NewGuid();
	Draft.bTerrain = Draft.bEnvironment = true;
	return Draft;
}

FName RailwayWizard::GeoId(const FRailwayRouteDraft& Draft) { return FName(Draft.RouteId + TEXT("_Geo")); }
FName RailwayWizard::TerrainId(const FRailwayRouteDraft& Draft) { return FName(Draft.RouteId + TEXT("_Terrain")); }

TArray<FString> RailwayWizard::AssetPackages(const FRailwayRouteDraft& Draft)
{
	return {Draft.Folder / GeoId(Draft).ToString(), Draft.Folder / TerrainId(Draft).ToString(), Draft.Folder / Draft.RouteId};
}

TArray<FString> RailwayWizard::GeodataPackages(const FRailwayRouteDraft& Draft)
{
	if (Draft.Geodata.IsEmpty()) return {};
	const FName Id(Draft.RouteId);
	return {Draft.Folder / FRailwayGeodataImport::ReferenceId(Id).ToString(), Draft.Folder / FRailwayGeodataImport::ManifestName(Id).ToString()};
}

FRailwayWizardIssue RailwayWizard::ToIssue(const FRailwayGeodataProblem& Problem)
{
	FRailwayWizardIssue Issue;
	Issue.Severity = Problem.Severity == ERailwayGeoDiagnosticSeverity::Error ? ERailwayIssueSeverity::Error : Problem.Severity == ERailwayGeoDiagnosticSeverity::Warning ? ERailwayIssueSeverity::Warning : ERailwayIssueSeverity::Info;
	Issue.Code = Problem.Code;
	Issue.What = Problem.What;
	Issue.Fix = Problem.Fix;
	Issue.Page = Problem.bReference ? ERailwayWizardPage::Reference : ERailwayWizardPage::Elevation;
	Issue.Field = Problem.Field;
	Issue.bGeodata = true;
	return Issue;
}

bool RailwayWizard::WantsTerrain(const FRailwayRouteDraft& Draft) { return Draft.bTerrain && Draft.bGeographic && Draft.Geodata.Reference.IsSet() && !Draft.Geodata.Elevation.IsEmpty(); }

void RailwayWizard::SyncGeodata(FRailwayRouteDraft& Draft)
{
	if (!ParseNumber(Draft.CorridorMeters, Draft.Geodata.HalfWidthMeters)) Draft.Geodata.HalfWidthMeters = 0;
}

FRailwayGeodataTarget RailwayWizard::GeodataTarget(const FRailwayRouteDraft& Draft)
{
	FRailwayGeodataTarget Target;
	Target.RouteId = FName(Draft.RouteId);
	if (Draft.Geodata.IsEmpty() || !Draft.bGeographic || HasErrors(Check(Draft, ERailwayWizardPage::Origin))) return Target;
	TStrongObjectPtr Geo(NewObject<URailwayGeoDefinition>());
	TStrongObjectPtr Terrain(NewObject<URailwayTerrainDefinition>());
	TStrongObjectPtr Route(NewObject<URailwayRouteDefinition>());
	FText Ignored;
	auto Copy = Draft;
	Copy.CorridorMeters = TEXT("3000"); // the origin does not depend on it
	if (MakeDefinitions(Copy, *Geo, *Terrain, *Route, Ignored)) Target.Geo.Reset(Geo.Get());
	return Target;
}

FString RailwayWizard::LevelPackage(const FRailwayRouteDraft& Draft) { return Draft.bNewLevel ? Draft.Folder / Draft.LevelName : Draft.ExistingLevel; }

FString RailwayWizard::PackageFile(const FString& Package, bool bMap)
{
	return FPackageName::LongPackageNameToFilename(Package, bMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension());
}

FRailwayDraftSystems RailwayWizard::Systems(const FRailwayRouteDraft& Draft)
{
	if (!Draft.bGeographic) return {};
	if (!Draft.bUsePreset) return {Draft.GeographicCode.TrimStartAndEnd(), Draft.VerticalCode.TrimStartAndEnd(), Draft.ProjectedCode.TrimStartAndEnd(), {}};
	double Lat = 0, Lon = 0;
	const auto* Preset = ParseNumber(Draft.Latitude, Lat) && ParseNumber(Draft.Longitude, Lon) ? Railway::Geo::SuggestCrs(Lat, Lon) : nullptr;
	return Preset ? FRailwayDraftSystems{Preset->GeographicCode, Preset->VerticalCode, Preset->ProjectedCode, FString(Preset->Region) + TEXT(": ") + Preset->Name} : FRailwayDraftSystems();
}

TArray<FRailwayWizardIssue> RailwayWizard::Check(const FRailwayRouteDraft& Draft, ERailwayWizardPage Page)
{
	TArray<FRailwayWizardIssue> Issues;
	const FChecker Checker{Draft, Page, Issues};
	switch (Page)
	{
	case ERailwayWizardPage::General: Checker.General(); break;
	case ERailwayWizardPage::Origin: Checker.Origin(); break;
	case ERailwayWizardPage::Reference: Checker.Reference(); break;
	case ERailwayWizardPage::Elevation: Checker.Elevation(); break;
	case ERailwayWizardPage::Level: Checker.Level(); break;
	case ERailwayWizardPage::Imagery: Checker.Imagery(); break;
	default: break;
	}
	Issues.StableSort([](const auto& A, const auto& B) { return A.Severity > B.Severity; });
	return Issues;
}

TArray<FRailwayWizardIssue> RailwayWizard::CheckAll(const FRailwayRouteDraft& Draft)
{
	TArray<FRailwayWizardIssue> Issues;
	for (int32 Page = 0; Page < int32(ERailwayWizardPage::Summary); ++Page) Issues.Append(Check(Draft, ERailwayWizardPage(Page)));
	Issues.StableSort([](const auto& A, const auto& B) { return A.Severity > B.Severity; });
	return Issues;
}

bool RailwayWizard::HasErrors(const TArray<FRailwayWizardIssue>& Issues)
{
	return Issues.ContainsByPredicate([](const auto& Issue) { return Issue.Severity == ERailwayIssueSeverity::Error; });
}

bool RailwayWizard::MakeDefinitions(const FRailwayRouteDraft& Draft, URailwayGeoDefinition& Geo, URailwayTerrainDefinition& Terrain, URailwayRouteDefinition& Route, FText& Error)
{
	using namespace Railway::Geo;
	Error = LOCTEXT("DraftInvalid", "The inputs contain errors. Check the page Summary.");
	const FString Name = Draft.Name.TrimStartAndEnd();
	double Heading = 0, Width = 0;
	if (!ParseNumber(Draft.Heading, Heading) || !ParseNumber(Draft.CorridorMeters, Width)) return false;

	Geo.DefinitionId = GeoId(Draft);
	Geo.DisplayName = FText::FromString(Name + TEXT(" - geo reference"));
	Geo.HeadingRadians = FMath::DegreesToRadians(Heading);
	Geo.bHasGeographicReference = Draft.bGeographic;
	if (Draft.bGeographic)
	{
		const auto Codes = Systems(Draft);
		if (!ParseNumber(Draft.Latitude, Geo.LatitudeDegrees) || !ParseNumber(Draft.Longitude, Geo.LongitudeDegrees) || !ParseNumber(Draft.Height, Geo.ElevationMeters)
			|| MakeCrsReference(Codes.Geographic, Geo.GeographicCrs) != EGeoImportStatus::Ok || MakeCrsReference(Codes.Vertical, Geo.VerticalCrs) != EGeoImportStatus::Ok
			|| (!Codes.Projected.IsEmpty() && MakeCrsReference(Codes.Projected, Geo.ReferenceProjectedCrs) != EGeoImportStatus::Ok)) return false;
		const bool bSurvey = Draft.HeightSource == ERailwayDraftHeightSource::OfficialSurvey;
		if (Draft.HeightSource == ERailwayDraftHeightSource::NotChosen) return false;
		Geo.OriginHeightSource = bSurvey ? ERailwayOriginHeightSource::OfficialSurvey : ERailwayOriginHeightSource::AssignedByUser;
		// The asset has one value for everything that is not a survey, so the note keeps the difference.
		Geo.OriginHeightNote = bSurvey ? TEXT("Official survey.") : Draft.HeightSource == ERailwayDraftHeightSource::Map ? TEXT("Read from a map.") : TEXT("Estimated or height system unknown.");
		if (const FString Note = Draft.HeightNote.TrimStartAndEnd(); !Note.IsEmpty()) Geo.OriginHeightNote += TEXT(" ") + Note;
		if (Draft.bGroundScale)
		{
			double Ellipsoidal = 0;
			if (!ParseNumber(Draft.EllipsoidalHeight, Ellipsoidal)) return false;
			const bool bWgs = Codes.Geographic == TEXT("4326") || Codes.Geographic == TEXT("4979"); // as in URailwayGeoSubsystem::MakeGeoFrame
			const auto Scale = ComputeGroundScaleFactor(bWgs ? FEllipsoid::Wgs84() : FEllipsoid::Grs80(), FMath::DegreesToRadians(Geo.LatitudeDegrees), Ellipsoidal);
			if (!Scale.IsOk()) return false;
			Geo.RouteProjectionScaleMode = ERailwayRouteProjectionScaleMode::GroundAtOrigin;
			Geo.RouteProjectionScaleFactor = Scale.Value();
			Geo.ScaleFactorSource = FString::Printf(TEXT("Ellipsoidal height %.17g m: %s"), Ellipsoidal, *Draft.EllipsoidalHeightSource.TrimStartAndEnd());
		}
	}

	Terrain.DefinitionId = TerrainId(Draft);
	Terrain.DisplayName = FText::FromString(Name + TEXT(" - terrain"));
	Terrain.Corridor.HalfWidthsMeters = {Width};
	if (Draft.Geodata.Reference.IsSet()) Terrain.Corridor.CentrelineSource = FRailwayGeodataImport::ReferenceId(FName(Draft.RouteId)); // imported in a later step
	auto& Level = Terrain.Levels.AddDefaulted_GetRef();
	Level.CellSizeMeters = double(1 << (2 * Draft.TerrainLevel));
	Level.TileSamples = 1021;
	Terrain.LandscapeSettings.QuadsPerSection = 255; // layout of the terrain corridor: 1020 quads per tile
	Terrain.LandscapeSettings.SectionsPerComponent = 1;
	Terrain.LandscapeSettings.ComponentsPerBlock = 4;

	Route.DefinitionId = FName(Draft.RouteId);
	Route.DisplayName = FText::FromString(Name);
	Route.Description = FText::FromString(Draft.Description.TrimStartAndEnd());
	Route.Region = FText::FromString(Draft.Place.TrimStartAndEnd());
	Route.Author = Draft.Author.TrimStartAndEnd();
	Route.DefaultGaugeMeters = GaugeMeters(Draft);
	Error = {};
	return true;
}

FVector RailwayWizard::AnchorLocation(const FRailwayRouteDraft& Draft)
{
	FVector Place = FVector::ZeroVector;
	const FString* Texts[] = {&Draft.WorldX, &Draft.WorldY, &Draft.WorldZ};
	for (int32 Axis = 0; Axis < 3; ++Axis) ParseNumber(*Texts[Axis], Place[Axis]);
	return Place * 100; // m to cm
}

TArray<FRailwaySummaryLine> RailwayWizard::Summary(const FRailwayRouteDraft& Draft)
{
	TArray<FRailwaySummaryLine> Lines;
	const auto Add = [&Lines](const FText& Topic, const FText& Label, const FText& Value) { Lines.Add({Topic, Label, Value}); };
	const auto Text = [](const FString& Value) { return Value.TrimStartAndEnd().IsEmpty() ? LOCTEXT("NotSet", "not set") : FText::FromString(Value); };
	const auto Source = [](const FRailwayGeodataEntry& Entry) { return Entry.DataRoot.ToString() + (Entry.Path.IsEmpty() ? FString() : TEXT(" / ") + Entry.Path); };

	Add(LOCTEXT("TopicRoute", "Route"), LOCTEXT("SumName", "Name"), Text(Draft.Name));
	Add({}, LOCTEXT("SumRegion", "Place / region"), Text(Draft.Place));
	Add({}, LOCTEXT("SumAuthor", "Author"), Text(Draft.Author));
	const double Gauge = GaugeMeters(Draft) * 1000;
	Add({}, LOCTEXT("SumGauge", "Default gauge"), Gauge == 0 ? LOCTEXT("NotSet", "not set") : FText::Format(LOCTEXT("SumGaugeValue", "{0} mm, preset for new tracks"), FText::FromString(FString::SanitizeFloat(Gauge, 0))));
	Add({}, LOCTEXT("SumId", "Route ID"), Text(Draft.RouteId));
	Add({}, LOCTEXT("SumFolder", "Folder"), Text(Draft.Folder));

	if (Draft.bGeographic)
	{
		const auto Codes = Systems(Draft);
		Add(LOCTEXT("TopicOrigin", "Origin (locked after creation)"), LOCTEXT("SumPosition", "Position"), FText::Format(LOCTEXT("SumPositionValue", "latitude {0}, longitude {1}"), Text(Draft.Latitude), Text(Draft.Longitude)));
		Add({}, LOCTEXT("SumHeight", "Height"), FText::Format(LOCTEXT("SumHeightValue", "{0} m, {1}"), Text(Draft.Height),
			Draft.HeightSource == ERailwayDraftHeightSource::OfficialSurvey ? LOCTEXT("SourceSurvey", "official survey") : Draft.HeightSource == ERailwayDraftHeightSource::Map ? LOCTEXT("SourceMap", "read from a map")
				: Draft.HeightSource == ERailwayDraftHeightSource::Estimate ? LOCTEXT("SourceEstimate", "estimated or height system unknown") : LOCTEXT("SourceNone", "source not chosen")));
		Add({}, LOCTEXT("SumSystems", "Coordinate systems"), FText::Format(LOCTEXT("SumSystemsValue", "position EPSG:{0}, heights EPSG:{1}, map EPSG:{2}"), Text(Codes.Geographic), Text(Codes.Vertical), Text(Codes.Projected)));
		Add({}, LOCTEXT("SumScale", "Scale"), Draft.bGroundScale ? FText::Format(LOCTEXT("ScaleGround", "true lengths at ground level, ellipsoidal height {0} m"), Text(Draft.EllipsoidalHeight)) : LOCTEXT("ScaleEllipsoid", "ellipsoid (standard)"));
	}
	else Add(LOCTEXT("TopicOriginLocal", "Origin (locked after creation)"), LOCTEXT("SumPlace", "Position"), LOCTEXT("SumLocal", "no place on Earth"));
	Add({}, LOCTEXT("SumHeading", "Direction"), FText::Format(LOCTEXT("SumHeadingValue", "{0} degrees clockwise from north"), Text(Draft.Heading)));

	TArray<FString> New;
	if (!Draft.RouteId.IsEmpty())
	{
		New = AssetPackages(Draft);
		New.Append(GeodataPackages(Draft));
	}
	if (Draft.bNewLevel && !Draft.LevelName.IsEmpty()) New.Add(LevelPackage(Draft));
	Add(LOCTEXT("TopicCreate", "Will be created"), LOCTEXT("SumAssets", "New files"), Text(FString::Join(New, TEXT("\n"))));
	Add({}, LOCTEXT("SumAnchor", "Route anchor"), FText::Format(LOCTEXT("SumAnchorValue", "in {0}, at X {1} m, Y {2} m, Z {3} m"),
		Draft.bNewLevel ? LOCTEXT("InNewLevel", "the new World Partition level") : FText::Format(LOCTEXT("InExisting", "the existing level {0}; nothing that is there is changed"), Text(Draft.ExistingLevel)), Text(Draft.WorldX), Text(Draft.WorldY), Text(Draft.WorldZ)));

	Add(LOCTEXT("TopicTerrain", "Prepared settings"), LOCTEXT("SumCorridor", "Terrain corridor"), FText::Format(LOCTEXT("SumCorridorValue", "{0} m on each side, heights every {1}"), Text(Draft.CorridorMeters), Meters(1 << (2 * FMath::Clamp(Draft.TerrainLevel, 0, 2)))));
	Add(LOCTEXT("TopicGeodata", "Geodata"), LOCTEXT("SumReference", "Reference line"), Draft.Geodata.Reference.IsSet() ? FText::Format(LOCTEXT("SumReferenceValue", "{0}, {1} {1}|plural(one=line,other=lines)"), FText::FromString(Source(Draft.Geodata.Reference)), Draft.Geodata.FeatureIds.Num()) : LOCTEXT("NoFiles", "none"));
	Add({}, LOCTEXT("SumElevation", "Elevation data"), Draft.Geodata.Elevation.IsEmpty() ? LOCTEXT("NoFiles", "none") : FText::FromString(FString::JoinBy(Draft.Geodata.Elevation, TEXT("\n"), Source)));
	for (const auto* Values : {&Draft.Geodata.ReferenceProvenance, &Draft.Geodata.ElevationProvenance})
		if (Values == &Draft.Geodata.ReferenceProvenance ? Draft.Geodata.Reference.IsSet() : !Draft.Geodata.Elevation.IsEmpty())
			Add({}, Values == &Draft.Geodata.ReferenceProvenance ? LOCTEXT("SumLineSource", "Source of the line") : LOCTEXT("SumHeightSource", "Source of the heights"), FText::Format(LOCTEXT("SumSourceValue", "{0}, {1}; licence {2}; {3}"), Text(Values->Provider), Text(Values->ProductName), Text(Values->LicenseId), Text(Values->Attribution)));
	const bool bTerrain = WantsTerrain(Draft);
	Add(LOCTEXT("TopicLevel", "Terrain and light"), LOCTEXT("SumTerrain", "Terrain"), bTerrain ? LOCTEXT("SumTerrainNow", "a native Landscape is generated and saved with the level")
		: Draft.bTerrain ? LOCTEXT("SumTerrainNoData", "none, because line or elevation data are missing; possible later with Tools > Railway > Generate Landscape") : LOCTEXT("SumTerrainLater", "not now; possible later with Tools > Railway > Generate Landscape"));
	Add({}, LOCTEXT("SumEnvironment", "Light and sky"), Draft.bEnvironment ? LOCTEXT("SumEnvironmentNow", "missing parts of the default environment are added") : LOCTEXT("SumEnvironmentNone", "nothing is added"));
	Add(LOCTEXT("TopicLater", "Not created now"), LOCTEXT("SumTracks", "Tracks"), LOCTEXT("SumTracksValue", "come with a later version"));
	Lines.Last().bLater = true;
	Add({}, LOCTEXT("SumImagery", "Imagery"), Draft.Imagery == ERailwayDraftImagery::None ? LOCTEXT("ImageryNone", "none") : LOCTEXT("ImageryWanted", "wish noted in the draft; comes with a later version"));
	return Lines;
}

TArray<UPackage*> RailwayWizard::UnsavedLevelPackages()
{
	TArray<UPackage*> Packages;
	FEditorFileUtils::GetDirtyWorldPackages(Packages);
	return Packages;
}

int32 RailwayWizard::CountAnchors(const FString& Package)
{
	int32 Count = 0;
	for (const FString& Folder : ULevel::GetExternalActorsPaths(Package))
	{
		TArray<FAssetData> Actors;
		auto& Registry = IAssetRegistry::GetChecked();
		Registry.ScanPathsSynchronous({Folder});
		Registry.GetAssetsByPath(FName(Folder), Actors, true, true);
		Count += Actors.FilterByPredicate([](const FAssetData& Actor) { return Actor.AssetClassPath == ARailwayRouteAnchor::StaticClass()->GetClassPathName(); }).Num();
	}
	return Count;
}

#undef LOCTEXT_NAMESPACE
