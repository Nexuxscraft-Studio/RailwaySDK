#include "TrackUnreal/RailwayTrackConversion.h"
#include "RailwayUnits.h"

namespace Railway::Track::Unreal
{
FTrackElementId ToElementId(const FGuid& Guid)
{
	return {(uint64(Guid.A) << 32) | Guid.B, (uint64(Guid.C) << 32) | Guid.D};
}

FGuid ToGuid(FTrackElementId Id)
{
	return FGuid(uint32(Id.Hi >> 32), uint32(Id.Hi), uint32(Id.Lo >> 32), uint32(Id.Lo));
}

bool ToDesc(const FRailwayAlignmentData& In, FTrackAlignmentDesc& Out, TArray<FText>& OutErrors)
{
	OutErrors.Reset();
	auto Require = [&](bool Valid, const FString& Field)
	{
		if (!Valid)
			OutErrors.Add(FText::Format(NSLOCTEXT("RailwayTrack", "InvalidField", "Invalid value for {0}"), FText::FromString(Field)));
	};
	auto Finite = [&](double Value, const FString& Field) { Require(FMath::IsFinite(Value), Field); };
	Require(In.SchemaVersion == 1, TEXT("SchemaVersion"));
	Require(!In.SegmentId.IsNone(), TEXT("SegmentId"));
	Finite(In.GaugeMeters, TEXT("GaugeMeters"));
	Finite(In.CantReferenceWidthMeters, TEXT("CantReferenceWidthMeters"));
	Finite(In.GaugeMeasurementDepthMeters, TEXT("GaugeMeasurementDepthMeters"));
	Finite(In.StartPositionMeters.X, TEXT("StartPositionMeters.X"));
	Finite(In.StartPositionMeters.Y, TEXT("StartPositionMeters.Y"));
	Finite(In.StartHeadingRadians, TEXT("StartHeadingRadians"));

	FTrackAlignmentDesc D;
	D.Id = TCHAR_TO_UTF8(*In.SegmentId.ToString());
	D.GaugeParams = {In.GaugeMeters, In.CantReferenceWidthMeters, In.GaugeMeasurementDepthMeters};
	D.bDeriveStartPoses = In.bDeriveStartPoses;
	D.StartPosition = {In.StartPositionMeters.X, In.StartPositionMeters.Y};
	D.StartHeading = In.StartHeadingRadians;
	switch (In.CantPivot)
	{
	case ERailwayCantPivot::Centerline: D.CantPivot = ECantPivot::Centerline; break;
	case ERailwayCantPivot::LowRail: D.CantPivot = ECantPivot::LowRail; break;
	default: Require(false, TEXT("CantPivot")); break;
	}

	D.Horizontal.reserve(In.HorizontalElements.Num());
	for (int32 I = 0; I < In.HorizontalElements.Num(); ++I)
	{
		const auto& E = In.HorizontalElements[I];
		const auto Path = FString::Printf(TEXT("HorizontalElements[%d]."), I);
		Require(E.ElementId.IsValid(), Path + TEXT("ElementId"));
		EHorizontalElementType Type = EHorizontalElementType::Straight;
		switch (E.Type)
		{
		case ERailwayHorizontalElementType::Straight: break;
		case ERailwayHorizontalElementType::Arc: Type = EHorizontalElementType::Arc; break;
		case ERailwayHorizontalElementType::Clothoid: Type = EHorizontalElementType::Clothoid; break;
		default: Require(false, Path + TEXT("Type")); break;
		}
		Finite(E.LengthMeters, Path + TEXT("LengthMeters"));
		Finite(E.StartCurvaturePerMeter, Path + TEXT("StartCurvaturePerMeter"));
		Finite(E.EndCurvaturePerMeter, Path + TEXT("EndCurvaturePerMeter"));
		Finite(E.StartPositionMeters.X, Path + TEXT("StartPositionMeters.X"));
		Finite(E.StartPositionMeters.Y, Path + TEXT("StartPositionMeters.Y"));
		Finite(E.StartHeadingRadians, Path + TEXT("StartHeadingRadians"));
		D.Horizontal.push_back({ToElementId(E.ElementId), Type, E.LengthMeters, E.StartCurvaturePerMeter,
			E.EndCurvaturePerMeter, {E.StartPositionMeters.X, E.StartPositionMeters.Y}, E.StartHeadingRadians});
	}
	D.Profile.reserve(In.ProfilePoints.Num());
	for (int32 I = 0; I < In.ProfilePoints.Num(); ++I)
	{
		const auto& P = In.ProfilePoints[I];
		const auto Path = FString::Printf(TEXT("ProfilePoints[%d]."), I);
		Finite(P.StationMeters, Path + TEXT("StationMeters"));
		Finite(P.ElevationMeters, Path + TEXT("ElevationMeters"));
		Finite(P.VerticalCurveLengthMeters, Path + TEXT("VerticalCurveLengthMeters"));
		D.Profile.push_back({P.StationMeters, P.ElevationMeters, P.VerticalCurveLengthMeters});
	}
	D.Cant.reserve(In.CantPoints.Num());
	for (int32 I = 0; I < In.CantPoints.Num(); ++I)
	{
		const auto& C = In.CantPoints[I];
		const auto Path = FString::Printf(TEXT("CantPoints[%d]."), I);
		Finite(C.StationMeters, Path + TEXT("StationMeters"));
		Finite(C.CantMeters, Path + TEXT("CantMeters"));
		Require(C.RampToNext == ERailwayCantRampShape::Linear, Path + TEXT("RampToNext"));
		D.Cant.push_back({C.StationMeters, C.CantMeters, ECantRampShape::Linear});
	}
	if (!OutErrors.IsEmpty()) return false;
	Out = MoveTemp(D);
	return true;
}

void FromDesc(const FTrackAlignmentDesc& In, FRailwayAlignmentData& D)
{
	D.GaugeMeters = In.GaugeParams.Gauge;
	D.CantReferenceWidthMeters = In.GaugeParams.CantReferenceWidth;
	D.GaugeMeasurementDepthMeters = In.GaugeParams.GaugeMeasurementDepth;
	D.CantPivot = In.CantPivot == ECantPivot::LowRail ? ERailwayCantPivot::LowRail : ERailwayCantPivot::Centerline;
	D.bDeriveStartPoses = In.bDeriveStartPoses;
	D.StartPositionMeters = FVector2D(In.StartPosition.X, In.StartPosition.Y);
	D.StartHeadingRadians = In.StartHeading;
	D.HorizontalElements.Reset(int32(In.Horizontal.size()));
	for (const auto& E : In.Horizontal)
	{
		auto& New = D.HorizontalElements.AddDefaulted_GetRef();
		New.ElementId = ToGuid(E.Id);
		New.Type = static_cast<ERailwayHorizontalElementType>(E.Type); // same order, see ToDesc
		New.LengthMeters = E.Length;
		New.StartCurvaturePerMeter = E.StartCurvature;
		New.EndCurvaturePerMeter = E.EndCurvature;
		New.StartPositionMeters = FVector2D(E.StartPosition.X, E.StartPosition.Y);
		New.StartHeadingRadians = E.StartHeading;
	}
	D.ProfilePoints.Reset(int32(In.Profile.size()));
	for (const auto& P : In.Profile)
	{
		auto& New = D.ProfilePoints.AddDefaulted_GetRef();
		New.StationMeters = P.Station;
		New.ElevationMeters = P.Elevation;
		New.VerticalCurveLengthMeters = P.VerticalCurveLength;
	}
	D.CantPoints.Reset(int32(In.Cant.size()));
	for (const auto& C : In.Cant)
	{
		auto& New = D.CantPoints.AddDefaulted_GetRef();
		New.StationMeters = C.Station;
		New.CantMeters = C.Cant;
	}
}

bool IsValidRouteToWorld(const FTransform& T)
{
	return !T.ContainsNaN() && T.GetScale3D().Equals(FVector::OneVector, 1e-12)
		&& FMath::Abs(T.GetRotation().SizeSquared() - 1.0) <= 1e-12;
}

FVector ToUnrealPosition(const FTrackVec3& P, const FTransform& RouteToWorld)
{
	auto Cm = [](double V) { return Units::ToUnrealCentimeters(Units::FMeters(V)).Value; };
	return RouteToWorld.TransformPositionNoScale(FVector(Cm(P.X), Cm(P.Y), Cm(P.Z)));
}

FTrackVec3 FromUnrealPosition(const FVector& Pcm, const FTransform& RouteToWorld)
{
	const FVector Local = RouteToWorld.InverseTransformPositionNoScale(Pcm);
	auto M = [](double V) { return Units::ToMeters(Units::FUnrealCentimeters(V)).Value; };
	return {M(Local.X), M(Local.Y), M(Local.Z)};
}

FVector ToUnrealDirection(const FTrackVec3& V, const FTransform& RouteToWorld)
{
	return RouteToWorld.TransformVectorNoScale(FVector(V.X, V.Y, V.Z));
}

FQuat ToUnrealRotation(const FTrackBasis& B, const FTransform& RouteToWorld)
{
	const FMatrix M(FPlane(B.T.X, B.T.Y, B.T.Z, 0), FPlane(B.R.X, B.R.Y, B.R.Z, 0),
		FPlane(B.U.X, B.U.Y, B.U.Z, 0), FPlane(0, 0, 0, 1));
	return (RouteToWorld.GetRotation() * FQuat(M)).GetNormalized();
}

FTransform ToUnrealTransform(const FTrackFrame& F, const FTransform& RouteToWorld)
{
	return FTransform(ToUnrealRotation(F.Basis, RouteToWorld), ToUnrealPosition(F.Origin, RouteToWorld));
}
}
