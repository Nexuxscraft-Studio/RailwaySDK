#include "RailwayTerrainCorridor.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "RailwayTerrainCorridor"

#if WITH_EDITOR
EDataValidationResult URailwayTerrainCorridorAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	auto Fail = [&](const FText& Text)
	{
		Context.AddError(Text);
		Result = EDataValidationResult::Invalid;
	};
	if (FormatVersion != CurrentFormatVersion) Fail(LOCTEXT("Version", "Unsupported corridor manifest version."));
	if (!FMath::IsFinite(Corridor.HalfWidthMeters) || Corridor.HalfWidthMeters <= 0)
		Fail(LOCTEXT("Width", "Corridor width must be a positive number of metres."));
	if (!Tiles.IsEmpty() && (RouteDefinitionId.IsNone() || OriginGroupHash.IsEmpty()))
		Fail(LOCTEXT("Route", "Planned tiles need a route and an origin group."));
	TSet<FIntVector> Keys;
	for (const auto& Tile : Tiles)
	{
		bool bDuplicate = false;
		Keys.Add(FIntVector(Tile.Level, Tile.Key.X, Tile.Key.Y), &bDuplicate);
		if (bDuplicate) Fail(FText::Format(LOCTEXT("Duplicate", "Tile {0} is listed twice."), FText::FromString(Tile.TileId)));
	}
	return Result == EDataValidationResult::Invalid ? Result : EDataValidationResult::Valid;
}
#endif

#undef LOCTEXT_NAMESPACE
