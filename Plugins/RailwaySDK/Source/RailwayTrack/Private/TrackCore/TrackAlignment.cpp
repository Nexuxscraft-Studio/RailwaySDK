#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackConstants.h"
#include <cmath>

namespace Railway::Track
{
double WrapAngle(double Angle)
{
	if (!std::isfinite(Angle))
	{
		return std::numeric_limits<double>::quiet_NaN();
	}
	const double Wrapped = std::remainder(Angle, 2 * K_Pi);
	return Wrapped == -K_Pi ? K_Pi : Wrapped;
}

ETrackStatus CantHeightToAngle(double Height, double Width, double& OutAngle)
{
	OutAngle = 0;
	if (!std::isfinite(Height) || !std::isfinite(Width) || std::abs(Height) >= Width)
	{
		return ETrackStatus::InvalidInput;
	}
	OutAngle = std::asin(Height / Width);
	return ETrackStatus::Ok;
}

ETrackStatus CantAngleToHeight(double Angle, double Width, double& OutHeight)
{
	OutHeight = 0;
	if (!std::isfinite(Angle) || !std::isfinite(Width) || Width <= 0 || std::abs(Angle) >= K_Pi / 2)
	{
		return ETrackStatus::InvalidInput;
	}
	OutHeight = Width * std::sin(Angle);
	return ETrackStatus::Ok;
}

FTrackBasis MakeTrackBasis(double Heading, double Pitch, double CantAngle)
{
	if (!std::isfinite(Heading) || !std::isfinite(Pitch) || !std::isfinite(CantAngle)
		|| std::abs(Pitch) >= K_Pi / 2 || std::abs(CantAngle) >= K_Pi / 2)
	{
		return {};
	}
	const double C = std::cos(Heading), S = std::sin(Heading);
	const double CP = std::cos(Pitch), SP = std::sin(Pitch);
	const FTrackVec3 T{C * CP, S * CP, SP};
	const FTrackVec3 Right{-S, C, 0};
	const FTrackVec3 Up{-C * SP, -S * SP, CP};
	const double CC = std::cos(CantAngle), SC = std::sin(CantAngle);
	return {T, Right * CC - Up * SC, Up * CC + Right * SC};
}

FTrackFrame OrientFrame(const FTrackFrame& Frame, ETrackDirection Direction)
{
	for (const auto V : {Frame.Origin, Frame.ReferencePoint, Frame.Basis.T, Frame.Basis.R, Frame.Basis.U})
	{
		if (!std::isfinite(V.X) || !std::isfinite(V.Y) || !std::isfinite(V.Z))
		{
			return {};
		}
	}
	for (double Value : {Frame.Station.Value, Frame.Distance.Value, Frame.Heading, Frame.Pitch, Frame.Grade,
		Frame.Curvature.Horizontal, Frame.Curvature.HorizontalRate, Frame.Curvature.Vertical,
		Frame.Cant.Height, Frame.Cant.Angle, Frame.Cant.Gradient})
	{
		if (!std::isfinite(Value))
		{
			return {};
		}
	}
	if (Direction == ETrackDirection::Forward)
	{
		return Frame;
	}
	if (Direction != ETrackDirection::Reverse)
	{
		return {};
	}
	FTrackFrame Result = Frame;
	Result.Basis.T = Frame.Basis.T * -1;
	Result.Basis.R = Frame.Basis.R * -1;
	Result.Heading = WrapAngle(WrapAngle(Frame.Heading) + K_Pi);
	Result.Pitch *= -1;
	Result.Grade *= -1;
	Result.Curvature.Horizontal *= -1;
	Result.Cant.Height *= -1;
	Result.Cant.Angle *= -1;
	return Result;
}
}
