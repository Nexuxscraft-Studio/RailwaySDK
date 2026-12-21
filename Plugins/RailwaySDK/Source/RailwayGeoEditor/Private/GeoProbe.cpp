#include "CrsTransformer.h"
#include "RailwayDefinitions.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/IConsoleManager.h"

namespace
{
void ProbeGeography(const TArray<FString>& Args)
{
	using namespace Railway::Geo;
	auto* Anchor = GEditor ? GEditor->GetSelectedActors()->GetTop<ARailwayRouteAnchor>() : nullptr;
	double Lat, Lon, Height;
	if (!Anchor || (Args.Num() != 3 && Args.Num() != 4) ||
		!LexTryParseString(Lat, *Args[0]) || !LexTryParseString(Lon, *Args[1]) ||
		!LexTryParseString(Height, *Args[2]))
	{
		UE_LOG(LogTemp, Warning, TEXT("Select a route anchor. Railway.Geo.Probe LatDeg LonDeg HeightM [ProjectedEPSG]"));
		return;
	}
	FText Error;
	if (!Anchor->RegisterRoute(Error))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s"), *Error.ToString());
		return;
	}
	const auto Id = Anchor->Route->DefinitionId;
	const auto* Registry = Anchor->GetWorld()->GetSubsystem<URailwayGeoSubsystem>();
	const auto Geo = Registry->GetRouteFrame(Id);
	if (!Geo || !(FMath::Abs(Lat) <= 90 && FMath::Abs(Lon) <= 180 && FMath::IsFinite(Height)))
	{
		UE_LOG(LogTemp, Warning, TEXT("Unsupported geographic frame or invalid input."));
		return;
	}
	const FGeoPoint Input{FMath::DegreesToRadians(Lat), FMath::DegreesToRadians(Lon), Height};
	const auto Route = Geo->Frame.FromGeographic(Input);
	const auto World = Registry->GeographicToWorldCm(Id, Input);
	if (!Route.IsOk() || !World)
	{
		UE_LOG(LogTemp, Warning, TEXT("Outside route or world domain."));
		return;
	}
	const auto Back = Registry->WorldToGeographic(Id, *World);
	if (!Back)
	{
		UE_LOG(LogTemp, Warning, TEXT("World inverse failed."));
		return;
	}
	const auto& P = Route.Value();
	UE_LOG(LogTemp, Display, TEXT("%s EPSG:%s H[%s:%s] Route m (%.6f %.6f %.6f) World cm %s Back (%.10f %.10f %.6f) gamma rad %.12f k %.12f True north %s Grid north %s"),
		*Id.ToString(), *Geo->GeographicCrs.Code, *Geo->VerticalCrs.Authority, *Geo->VerticalCrs.Code,
		P.X, P.Y, P.Z, *World->ToString(), FMath::RadiansToDegrees(Back->Geographic.LatRad),
		FMath::RadiansToDegrees(Back->Geographic.LonRad), Back->Geographic.HeightM,
		Back->Factors.ConvergenceRad, Back->Factors.PointScale, *Back->TrueNorthWorld.ToString(), *Back->GridNorthWorld.ToString());
	if (Args.Num() == 4)
	{
		auto Transformer = ICrsTransformer::Make();
		auto Source = Geo->GeographicCrs;
		// Height here is physical and belongs to the route, never to the EPSG 3D ellipsoid.
		if (Source.Code == TEXT("4937")) Source.Code = TEXT("4258");
		if (Source.Code == TEXT("4979")) Source.Code = TEXT("4326");
		Source.Kind = ERailwayCrsKind::Geographic2D;
		Source.Wkt2.Reset();
		auto Target = Source;
		Target.Kind = ERailwayCrsKind::Projected;
		Target.Code = Args[3];
		Target.Wkt2.Reset();
		const auto Info = Transformer->Describe(Target);
		if (Info.Status != EGeoImportStatus::Ok || Info.Value.Descriptor.Kind != "Projected")
		{
			UE_LOG(LogTemp, Warning, TEXT("Expected a projected EPSG code, received %s."), *Target.Code);
			return;
		}
		auto Forward = Transformer->Create(Source, Target);
		auto Inverse = Transformer->Create(Target, Source);
		FGeoVec3 XY{Lon, Lat, Height};
		if (!Forward.Value || !Inverse.Value ||
			Forward.Value->TransformInPlace(MakeArrayView(&XY, 1)) != EGeoImportStatus::Ok)
		{
			UE_LOG(LogTemp, Warning, TEXT("Projection unavailable. %s %s"), *Forward.Detail, *Inverse.Detail);
			return;
		}
		const auto Projected = XY;
		if (Inverse.Value->TransformInPlace(MakeArrayView(&XY, 1)) != EGeoImportStatus::Ok)
		{
			UE_LOG(LogTemp, Warning, TEXT("Projected inverse failed."));
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("EPSG:%s E/N in CRS units (%.6f %.6f) Back lat/lon (%.10f %.10f)"),
			*Target.Code, Projected.X, Projected.Y, XY.Y, XY.X);
	}
}
FAutoConsoleCommand ProbeCommand(TEXT("Railway.Geo.Probe"),
	TEXT("Selected anchor: LatDeg LonDeg HeightInRouteDatumM [ProjectedEPSG]"),
	FConsoleCommandWithArgsDelegate::CreateStatic(ProbeGeography));
}
