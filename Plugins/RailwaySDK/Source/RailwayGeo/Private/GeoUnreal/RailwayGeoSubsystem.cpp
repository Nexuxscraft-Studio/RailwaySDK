#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "RailwayDefinitions.h"
#include "RailwayUnits.h"

namespace
{
	bool IsRigid(const FTransform& Placement, bool bLandscape)
	{
		return Placement.IsValid() && Placement.GetScale3D() == FVector::OneVector &&
			(!bLandscape || (Placement.GetUnitAxis(EAxis::Z) - FVector::UpVector).Size() <= 1.e-9);
	}

	bool CheckDefinition(const URailwayDefinition* Definition, FText& OutError)
	{
		if (!IsValid(Definition))
		{
			OutError = FText::FromString(TEXT("Missing route, Geo or referenced terrain asset."));
			return false;
		}

		TArray<FText> Errors;
		if (!Definition->Validate(Errors))
		{
			OutError = FText::Join(FText::FromString(TEXT("\n")), Errors);
			return false;
		}
		return true;
	}
}

bool URailwayGeoSubsystem::ValidateRoute(const URailwayRouteDefinition* Route, const FTransform& Placement,
	bool& bLandscape, FText& OutError)
{
	OutError = FText::GetEmpty();
	bLandscape = false;
	if (!CheckDefinition(Route, OutError) || !CheckDefinition(Route->Geo.LoadSynchronous(), OutError))
	{
		return false;
	}

	if (!Route->Terrain.IsNull())
	{
		const auto* Terrain = Route->Terrain.LoadSynchronous();
		if (!CheckDefinition(Terrain, OutError))
		{
			return false;
		}
		bLandscape = Terrain->LandscapeSettings.bEnabled;
		if (Terrain->Geo != Route->Geo)
		{
			OutError = FText::FromString(TEXT("Route and terrain must reference the same Geo definition."));
			return false;
		}
		if (!Terrain->RuntimeData.IsNull())
		{
			const auto* Manifest = Terrain->RuntimeData.LoadSynchronous();
			if (!IsValid(Manifest) || Manifest->FormatVersion != 1 ||
				Manifest->OriginGroupHash != Route->Geo->ComputeOriginGroupHash())
			{
				OutError = FText::FromString(TEXT("Missing, unsupported or stale terrain manifest."));
				return false;
			}
		}
	}
	if (!IsRigid(Placement, bLandscape))
	{
		OutError = FText::FromString(TEXT("RouteToWorld must be rigid with unit scale. Landscape permits yaw only."));
		return false;
	}
	return true;
}

bool URailwayGeoSubsystem::HasOtherAnchor(FName Id, const ARailwayRouteAnchor* Anchor) const
{
	const auto* Entry = Routes.Find(Id);
	return Entry && Entry->Anchor.IsValid() && Entry->Anchor.Get() != Anchor;
}

bool URailwayGeoSubsystem::RegisterAnchor(ARailwayRouteAnchor* Anchor, FText& OutError)
{
	if (!IsValid(Anchor) || Anchor->GetWorld() != GetWorld() || Anchor->IsTemplate())
	{
		OutError = FText::FromString(TEXT("Missing anchor or wrong world."));
		return false;
	}

	// Remove stale identity even when the new assignment proves invalid.
	UnregisterAnchor(Anchor);
	const auto* Route = Anchor->Route.LoadSynchronous();
	bool bLandscape = false;
	if (!ValidateRoute(Route, Anchor->GetActorTransform(), bLandscape, OutError))
	{
		return false;
	}
	if (HasOtherAnchor(Route->DefinitionId, Anchor))
	{
		OutError = FText::FromString(FString::Printf(TEXT("Duplicate route anchor for %s."), *Route->DefinitionId.ToString()));
		return false;
	}

	TSharedPtr<const FRailwayGeoFrame> Geography = MakeGeoFrame(*Route->Geo.Get(), OutError);
	if (!Geography && !OutError.IsEmpty())
	{
		return false;
	}
	Routes.Add(Route->DefinitionId, FEntry{Anchor, Anchor->Route.ToSoftObjectPath(), bLandscape, Geography});
	return true;
}

TSharedPtr<const FRailwayGeoFrame> URailwayGeoSubsystem::MakeGeoFrame(const URailwayGeoDefinition& Geo, FText& OutError)
{
	OutError = FText::GetEmpty();
	// Never infer a datum for local, custom or unsupported geographic systems.
	const auto& Crs = Geo.GeographicCrs;
	const bool bGrs = Crs.Code == TEXT("4258") || Crs.Code == TEXT("4937");
	const bool bWgs = Crs.Code == TEXT("4326") || Crs.Code == TEXT("4979");
	if (!Geo.bHasGeographicReference || Crs.Authority != TEXT("EPSG") || !(bGrs || bWgs))
	{
		return nullptr;
	}
	using namespace Railway::Geo;
	const auto Frame = FRouteFrame::Create({true, bGrs ? FEllipsoid::Grs80() : FEllipsoid::Wgs84(),
		FMath::DegreesToRadians(Geo.LatitudeDegrees), FMath::DegreesToRadians(Geo.LongitudeDegrees),
		Geo.ElevationMeters, Geo.HeadingRadians, Geo.RouteProjectionScaleFactor});
	if (!Frame.IsOk())
	{
		OutError = FText::FromString(TEXT("Invalid geographic route frame."));
		return nullptr;
	}
	return MakeShared<FRailwayGeoFrame>(FRailwayGeoFrame{Frame.Value(), Crs, Geo.VerticalCrs,
		Geo.ComputeOriginGroupHash(), Geo.HeadingRadians});
}

void URailwayGeoSubsystem::UnregisterAnchor(ARailwayRouteAnchor* Anchor)
{
	for (auto It = Routes.CreateIterator(); It; ++It)
	{
		if (!It.Value().Anchor.IsValid() || It.Value().Anchor.Get() == Anchor)
		{
			It.RemoveCurrent();
		}
	}
}

void URailwayGeoSubsystem::Deinitialize()
{
	Routes.Reset();
	Super::Deinitialize();
}

TOptional<FTransform> URailwayGeoSubsystem::GetRouteToWorld(FName Id) const
{
	const auto* Entry = Routes.Find(Id);
	const auto* Anchor = Entry ? Entry->Anchor.Get() : nullptr;
	const auto* Loaded = Anchor ? Anchor->Route.Get() : nullptr;
	if (Anchor && (!Loaded || Loaded->DefinitionId == Id) && Anchor->Route.ToSoftObjectPath() == Entry->RoutePath && IsRigid(Anchor->GetActorTransform(), Entry->bLandscape))
	{
		return Anchor->GetActorTransform();
	}
	return {};
}

TOptional<FVector> URailwayGeoSubsystem::RouteToWorldCm(FName Id, const Railway::Geo::FGeoVec3& RouteM) const
{
	using namespace Railway::Units;
	if (const auto Placement = GetRouteToWorld(Id))
	{
		const auto Cm = [](double M) { return ToUnrealCentimeters(FMeters(M)).Value; };
		if (!FMath::IsFinite(Cm(RouteM.X)) || !FMath::IsFinite(Cm(RouteM.Y)) || !FMath::IsFinite(Cm(RouteM.Z)))
		{
			return {};
		}
		const FVector Point = Placement->TransformPosition(FVector(Cm(RouteM.X), Cm(RouteM.Y), Cm(RouteM.Z)));
		if (!Point.ContainsNaN())
		{
			return Point;
		}
	}
	return {};
}

TOptional<Railway::Geo::FGeoVec3> URailwayGeoSubsystem::WorldCmToRoute(FName Id, const FVector& WorldCm) const
{
	using namespace Railway::Units;
	if (const auto Placement = GetRouteToWorld(Id))
	{
		const auto M = [](double Cm) { return ToMeters(FUnrealCentimeters(Cm)).Value; };
		if (WorldCm.ContainsNaN())
		{
			return {};
		}
		const FVector Point = Placement->InverseTransformPosition(WorldCm);
		if (!Point.ContainsNaN())
		{
			return Railway::Geo::FGeoVec3{M(Point.X), M(Point.Y), M(Point.Z)};
		}
	}
	return {};
}

bool URailwayGeoSubsystem::ValidatePlacement(FName Id, const FTransform& ActualWorld,
	const FTransform& ExpectedRouteLocalCm, FText& OutError) const
{
	if (const auto Placement = GetRouteToWorld(Id); Placement && IsRigid(ActualWorld, false) && IsRigid(ExpectedRouteLocalCm, false))
	{
		const FTransform Expected = ExpectedRouteLocalCm * *Placement;
		// acos(dot) loses precision near identity. Use the relative quaternion's half-angle.
		const FQuat Delta = ActualWorld.GetRotation() * Expected.GetRotation().Inverse();
		const double Angle = 2.0 * FMath::Atan2(FVector(Delta.X, Delta.Y, Delta.Z).Size(), FMath::Abs(Delta.W));
		if (Angle <= 1.e-9 && FVector::Dist(ActualWorld.GetLocation(), Expected.GetLocation()) <= 1.e-3)
		{
			OutError = FText::GetEmpty();
			return true;
		}
	}
	OutError = FText::FromString(TEXT("Missing route or actor placement inconsistent with RouteToWorld."));
	return false;
}

TSharedPtr<const FRailwayGeoFrame> URailwayGeoSubsystem::GetRouteFrame(FName Id) const
{
	if (!GetRouteToWorld(Id)) return {};
	return Routes.FindChecked(Id).Geography;
}

TOptional<FVector> URailwayGeoSubsystem::GeographicToWorldCm(FName Id, const Railway::Geo::FGeoPoint& Point) const
{
	if (const auto Geo = GetRouteFrame(Id))
	{
		const auto Local = Geo->Frame.FromGeographic(Point);
		if (Local.IsOk()) return RouteToWorldCm(Id, Local.Value());
	}
	return {};
}

TOptional<FRailwayWorldGeography> URailwayGeoSubsystem::WorldToGeographic(FName Id, const FVector& WorldCm) const
{
	const auto Geo = GetRouteFrame(Id);
	const auto Local = WorldCmToRoute(Id, WorldCm);
	if (!Geo || !Local) return {};
	const auto Point = Geo->Frame.ToGeographic(*Local);
	const auto Factors = Geo->Frame.Distortion(*Local);
	if (!Point.IsOk() || !Factors.IsOk()) return {};

	const auto Placement = GetRouteToWorld(Id);
	const auto North = [&](double Angle)
	{
		return Placement->TransformVectorNoScale(FVector(FMath::Cos(Angle), -FMath::Sin(Angle), 0));
	};
	return FRailwayWorldGeography{Point.Value(), Factors.Value(),
		North(Geo->HeadingRad + Factors.Value().ConvergenceRad), North(Geo->HeadingRad)};
}
