#pragma once

#include "CoreMinimal.h"
#include "RailwayTerrainCorridor.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/SLeafWidget.h"

namespace RailwayCorridorUi
{
inline FLinearColor CoverageColor(const FRailwayCorridorTile& T)
{
	switch (T.Coverage)
	{
	case ERailwayTileCoverage::Full: return FLinearColor(0.05f, 0.35f, 0.10f);
	case ERailwayTileCoverage::Partial: return FLinearColor(0.60f, 0.40f, 0.02f);
	case ERailwayTileCoverage::Missing: return FLinearColor(0.50f, 0.05f, 0.05f);
	default: return FLinearColor(0.15f, 0.15f, 0.15f);
	}
}

/** Top view of the planned tiles: coverage colour, generation frame and reference lines. As seen from above: X to the right, Y down. */
class SRailwayTileMap final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SRailwayTileMap) {}
		SLATE_ATTRIBUTE(const URailwayTerrainCorridorAsset*, Manifest)
		SLATE_ARGUMENT_DEFAULT(FVector2D, Size) = FVector2D(420, 420);
		SLATE_EVENT(TDelegate<void(int32)>, OnTile)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Manifest = Args._Manifest;
		OnTile = Args._OnTile;
		Size = Args._Size;
		SetClipping(EWidgetClipping::ClipToBounds);
	}

	/** Lines are cached: the paint pass must not load assets. */
	TArray<TArray<FVector2D>> Lines;

	virtual FVector2D ComputeDesiredSize(float) const override { return Size; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle&, bool) const override
	{
		const FSlateBrush* White = FAppStyle::GetBrush("WhiteBrush");
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(), White, ESlateDrawEffect::None, FLinearColor(0.01f, 0.01f, 0.01f));
		const auto* M = Manifest.Get();
		FView V;
		if (!M || !MakeView(*M, Geometry, V)) return Layer;
		for (const auto& T : M->Tiles)
		{
			const FVector2D A = V.ToLocal(T.MinRouteMeters), B = V.ToLocal(T.MaxRouteMeters);
			const bool bDone = T.Generation == ERailwayTileGeneration::Generated;
			const bool bAttention = T.Generation == ERailwayTileGeneration::OutOfDate || T.Generation == ERailwayTileGeneration::Failed;
			const float Frame = bDone || bAttention ? 3.f : 1.f;
			auto Box = [&](FVector2D Lo, FVector2D Hi, int32 L, FLinearColor Color)
			{
				if (Hi.X > Lo.X && Hi.Y > Lo.Y)
					FSlateDrawElement::MakeBox(Out, L, Geometry.ToPaintGeometry(Hi - Lo, FSlateLayoutTransform(Lo)), White, ESlateDrawEffect::None, Color);
			};
			Box(A + FVector2D(0.5), B - FVector2D(0.5), Layer + 1, bDone ? FLinearColor(0.10f, 0.35f, 1.f) : bAttention ? FLinearColor(1.f, 0.25f, 0.f) : FLinearColor(0.35f, 0.35f, 0.35f));
			Box(A + FVector2D(0.5 + Frame), B - FVector2D(0.5 + Frame), Layer + 2, CoverageColor(T));
		}
		for (const auto& Line : Lines)
		{
			TArray<FVector2D> Points;
			for (const FVector2D& P : Line) Points.Add(V.ToLocal(P));
			FSlateDrawElement::MakeLines(Out, Layer + 3, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, FLinearColor::White, true, 2.f);
		}
		return Layer + 3;
	}

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		const auto* M = Manifest.Get();
		FView V;
		if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !M || !MakeView(*M, Geometry, V)) return FReply::Unhandled();
		const FVector2D P = V.ToRoute(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
		for (int32 K = 0; K < M->Tiles.Num(); ++K)
		{
			const auto& T = M->Tiles[K];
			if (P.X < T.MinRouteMeters.X || P.Y < T.MinRouteMeters.Y || P.X >= T.MaxRouteMeters.X || P.Y >= T.MaxRouteMeters.Y) continue;
			OnTile.ExecuteIfBound(K);
			break;
		}
		return FReply::Handled();
	}

private:
	struct FView
	{
		FVector2D Centre, Middle;
		double Scale = 1;
		FVector2D ToLocal(FVector2D P) const { return Middle + (P - Centre) * Scale; }
		FVector2D ToRoute(FVector2D L) const { return Centre + (L - Middle) / Scale; }
	};

	static bool MakeView(const URailwayTerrainCorridorAsset& M, const FGeometry& Geometry, FView& V)
	{
		FBox2D Box(ForceInit);
		for (const auto& T : M.Tiles) { Box += T.MinRouteMeters; Box += T.MaxRouteMeters; }
		const FVector2D Room(Geometry.GetLocalSize());
		if (!Box.bIsValid || Room.GetMin() < 40) return false;
		V.Centre = Box.GetCenter();
		V.Middle = Room / 2;
		V.Scale = FMath::Min((Room.X - 20) / Box.GetSize().X, (Room.Y - 20) / Box.GetSize().Y);
		return true;
	}

	TAttribute<const URailwayTerrainCorridorAsset*> Manifest;
	TDelegate<void(int32)> OnTile;
	FVector2D Size;
};
}
