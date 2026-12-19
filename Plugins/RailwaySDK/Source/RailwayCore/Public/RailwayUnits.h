#pragma once

#include <numbers>

namespace Railway::Units
{
template<typename Tag>
struct TQuantity
{
	double Value;
	explicit constexpr TQuantity(double InValue) : Value(InValue) {}
};

using FMeters = TQuantity<struct FMetersTag>;
using FUnrealCentimeters = TQuantity<struct FUnrealCentimetersTag>;
constexpr FUnrealCentimeters ToUnrealCentimeters(FMeters Input) { return FUnrealCentimeters(Input.Value * 100.0); }
constexpr FMeters ToMeters(FUnrealCentimeters Input) { return FMeters(Input.Value / 100.0); }

using FMetersPerSecond = TQuantity<struct FMetersPerSecondTag>;
using FKilometersPerHour = TQuantity<struct FKilometersPerHourTag>;
constexpr FKilometersPerHour ToKilometersPerHour(FMetersPerSecond Input) { return FKilometersPerHour(Input.Value * 3.6); }
constexpr FMetersPerSecond ToMetersPerSecond(FKilometersPerHour Input) { return FMetersPerSecond(Input.Value / 3.6); }

using FRadians = TQuantity<struct FRadiansTag>;
using FDegrees = TQuantity<struct FDegreesTag>;
constexpr FDegrees ToDegrees(FRadians Input) { return FDegrees(Input.Value * (180.0 / std::numbers::pi)); }
constexpr FRadians ToRadians(FDegrees Input) { return FRadians(Input.Value / (180.0 / std::numbers::pi)); }

using FKilograms = TQuantity<struct FKilogramsTag>;
using FTonnes = TQuantity<struct FTonnesTag>;
constexpr FTonnes ToTonnes(FKilograms Input) { return FTonnes(Input.Value * 0.001); }
constexpr FKilograms ToKilograms(FTonnes Input) { return FKilograms(Input.Value / 0.001); }

using FNewtons = TQuantity<struct FNewtonsTag>;
using FKilonewtons = TQuantity<struct FKilonewtonsTag>;
constexpr FKilonewtons ToKilonewtons(FNewtons Input) { return FKilonewtons(Input.Value * 0.001); }
constexpr FNewtons ToNewtons(FKilonewtons Input) { return FNewtons(Input.Value / 0.001); }
}
