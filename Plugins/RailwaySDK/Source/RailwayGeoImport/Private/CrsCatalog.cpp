#include "CrsCatalog.h"

namespace Railway::Geo
{
namespace
{
constexpr const TCHAR* Germany = TEXT("Germany");
constexpr const TCHAR* PresetSource = TEXT("EPSG registry of PROJ 9.1.1; AdV: ETRS89/UTM and DHHN2016 are the official systems");
constexpr const TCHAR* PresetDate = TEXT("2026-12-24");

const FCrsPreset Presets[] = {
	{Germany, TEXT("ETRS89 / UTM zone 31N, heights DHHN2016 (NHN)"), TEXT("4258"), TEXT("25831"), TEXT("7837"), {{5.86, 47.27}, {6., 55.09}}, PresetSource, PresetDate},
	{Germany, TEXT("ETRS89 / UTM zone 32N, heights DHHN2016 (NHN)"), TEXT("4258"), TEXT("25832"), TEXT("7837"), {{6., 47.27}, {12., 55.09}}, PresetSource, PresetDate},
	{Germany, TEXT("ETRS89 / UTM zone 33N, heights DHHN2016 (NHN)"), TEXT("4258"), TEXT("25833"), TEXT("7837"), {{12., 47.27}, {15.05, 55.09}}, PresetSource, PresetDate}};

/** Opening the registry takes milliseconds and the wizard checks after each key press, so answers are kept. */
const FGeoImportResult<FCrsInfo>& Describe(const FString& Code)
{
	static TMap<FString, FGeoImportResult<FCrsInfo>> Known;
	if (const auto* Found = Known.Find(Code)) return *Found;
	FRailwayCrsReference Ref;
	Ref.Authority = TEXT("EPSG");
	Ref.Code = Code;
	return Known.Add(Code, ICrsTransformer::Make()->Describe(Ref));
}

ERailwayCrsKind KindOf(const FCrsInfo& Info)
{
	const std::string& Kind = Info.Descriptor.Kind;
	return Kind == "Geographic2D" ? ERailwayCrsKind::Geographic2D : Kind == "Geographic3D" ? ERailwayCrsKind::Geographic3D
		: Kind == "Projected" ? ERailwayCrsKind::Projected : Kind == "Vertical" ? ERailwayCrsKind::Vertical
		: Kind == "Geocentric" ? ERailwayCrsKind::Geocentric : ERailwayCrsKind::None;
}

bool Contains(const FCrsInfo& Info, double Lat, double Lon)
{
	if (!Info.AreaDegrees) return true; // the registry states no area
	const auto& Box = *Info.AreaDegrees;
	const bool bLon = Box.Min.X <= Box.Max.X ? Lon >= Box.Min.X && Lon <= Box.Max.X : Lon >= Box.Min.X || Lon <= Box.Max.X; // antimeridian
	return bLon && Lat >= Box.Min.Y && Lat <= Box.Max.Y;
}
}

TConstArrayView<FCrsPreset> CrsPresets() { return Presets; }

const FCrsPreset* SuggestCrs(double Lat, double Lon)
{
	const FCrsPreset* Best = nullptr;
	for (const auto& Preset : Presets)
	{
		const auto& Box = Preset.AreaDegrees;
		if (Lat >= Box.Min.Y && Lat <= Box.Max.Y && Lon >= Box.Min.X && Lon <= Box.Max.X) Best = &Preset; // west to east
	}
	return Best;
}

EGeoImportStatus MakeCrsReference(const FString& Code, FRailwayCrsReference& Out)
{
	const auto& Found = Describe(Code);
	if (Found.Status != EGeoImportStatus::Ok) return Found.Status;
	const ERailwayCrsKind Kind = KindOf(Found.Value);
	if (Kind == ERailwayCrsKind::None) return EGeoImportStatus::Unsupported;
	Out = {};
	Out.Authority = TEXT("EPSG");
	Out.Code = Code;
	Out.Kind = Kind;
	if (Kind == ERailwayCrsKind::Vertical) Out.HeightKind = ERailwayHeightKind(Found.Value.Descriptor.HeightKind);
	Out.Resolution = ERailwayCrsResolution::AssignedByUser;
	Out.CachedName = Found.Value.Name;
	return EGeoImportStatus::Ok;
}
static_assert(int(ERailwayHeightKind::Normal) == int(EHeightKind::Normal) && int(ERailwayHeightKind::LocalUnspecified) == int(EHeightKind::LocalUnspecified));

TArray<EOriginProblem> ValidateOrigin(double Lat, double Lon, double Height, const FString& Geographic, const FString& Vertical, const FString& Projected)
{
	using enum EOriginProblem;
	TArray<EOriginProblem> Problems;
	const bool bLat = FMath::IsFinite(Lat) && FMath::Abs(Lat) <= 90, bLon = FMath::IsFinite(Lon) && FMath::Abs(Lon) <= 180;
	if (!bLat) Problems.Add(LatitudeInvalid);
	if (!bLon) Problems.Add(LongitudeInvalid);
	if (!FMath::IsFinite(Height)) Problems.Add(HeightInvalid);

	const auto& G = Describe(Geographic);
	if (G.Status == EGeoImportStatus::TransformUnavailable)
	{
		Problems.Add(RegistryUnavailable);
		return Problems;
	}
	const auto CheckArea = [&](const FCrsInfo& Info, EOriginProblem Outside) { if (bLat && bLon && !Contains(Info, Lat, Lon)) Problems.Add(Outside); };

	const ERailwayCrsKind GeoKind = G.Status == EGeoImportStatus::Ok ? KindOf(G.Value) : ERailwayCrsKind::None;
	if (GeoKind != ERailwayCrsKind::Geographic2D && GeoKind != ERailwayCrsKind::Geographic3D) Problems.Add(GeographicUnknown);
	else if (Geographic != TEXT("4258") && Geographic != TEXT("4937") && Geographic != TEXT("4326") && Geographic != TEXT("4979")) // see URailwayGeoSubsystem::MakeGeoFrame
		Problems.Add(GeographicUnsupported);
	else CheckArea(G.Value, OutsideGeographicArea);

	const auto& V = Describe(Vertical);
	if (V.Status != EGeoImportStatus::Ok || KindOf(V.Value) != ERailwayCrsKind::Vertical) Problems.Add(VerticalUnknown);
	else if (const auto Kind = V.Value.Descriptor.HeightKind; Kind == EHeightKind::Ellipsoidal) Problems.Add(VerticalNotPhysical);
	else if (Kind == EHeightKind::None || Kind == EHeightKind::LocalUnspecified) Problems.Add(VerticalUnsupported);
	else CheckArea(V.Value, OutsideVerticalArea);

	if (!Projected.IsEmpty())
	{
		const auto& P = Describe(Projected);
		if (P.Status != EGeoImportStatus::Ok || KindOf(P.Value) != ERailwayCrsKind::Projected) Problems.Add(ProjectedUnknown);
		else
		{
			// 4937 and 4979 are the 3D forms of 4258 and 4326.
			const FString Base = Geographic == TEXT("4937") ? TEXT("4258") : Geographic == TEXT("4979") ? TEXT("4326") : Geographic;
			if (P.Value.GeographicCode != Base) Problems.Add(ProjectedOtherDatum);
			CheckArea(P.Value, OutsideProjectedArea);
		}
	}
	return Problems;
}
}
