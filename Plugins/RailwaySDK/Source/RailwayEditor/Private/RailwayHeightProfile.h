#pragma once

#include "RailwayProfileTerrain.h"
#include "RailwayTrackDraft.h"
#include "Widgets/SWidget.h"

/**
 * One track as a height profile: what is shown where, the selected points, and the changes of heights and cant. The widget only draws it
 * and passes the mouse on. All changes go to the shared draft. Pixels are Slate units inside the widget, stations and heights are
 * route-local metres; ToShown adds the height of the route origin.
 */
class FRailwayHeightProfile
{
public:
	enum class EPoints : uint8 { Heights, Cant };
	struct FHit { EPoints Kind = EPoints::Heights; int32 Index = INDEX_NONE; };

	FRailwayHeightProfile();
	~FRailwayHeightProfile();
	UE_NONCOPYABLE(FRailwayHeightProfile); // it is registered with the asset registry

	// What is shown
	/** Follows selection, saved data and draft. False: there is no track. */
	bool Update();
	/** Moves the elevation data on by one tile. */
	void Tick();
	FName Track() const { return Id; }
	double Length() const { return Geometry ? Geometry->GetHorizontalLength() : 0; }
	const std::shared_ptr<const Railway::Track::FTrackAlignment>& Alignment() const { return Geometry; }
	const Railway::Track::FTrackAlignmentDesc& Desc() const { return Data; } // without superfluous points of heights
	const std::vector<Railway::Edit::FProfilePointInfo>& Infos() const { return Info; }
	const std::vector<double>& Borders() const { return Edges; }
	const FRailwayProfileTerrain& Terrain() const { return Ground; }
	bool HasTerrainData() const { return bTerrainData; }
	/** More than one manifest belongs to the route, so none is used. */
	bool HasSeveralManifests() const { return bSeveral; }
	double ToShown(double Z) const { return Z + Offset; }
	double ToLocal(double Shown) const { return Shown - Offset; }
	double ElevationAt(double Station) const;
	double GradeAt(double Station) const;

	// Places in the widget
	void SetSize(const FVector2D& NewSize);
	double Left() const { return 58; }
	double Right() const { return FMath::Max(Left() + 10, Size.X - 8); }
	/** The bands below the heights become lower in a small window. */
	double Bottom() const { return FMath::Max(40., Size.Y - Bands()); }
	struct FBand { double Top, Bottom; };
	FBand StationBand() const { return {Bottom(), Bottom() + 18}; }
	FBand GradeBand() const { return {Bottom() + 18, Bottom() + 37}; }
	FBand PlanBand() const { return {Bottom() + 37, Bottom() + 37 + (Bands() - 39) * .4}; }
	FBand CantBand() const { return {PlanBand().Bottom, Bottom() + Bands() - 2}; }
	double X(double Station) const { return Left() + (Station - First) * PerMeter; }
	double StationAt(double PixelX) const { return First + (PixelX - Left()) / PerMeter; }
	double Y(double Z) const;
	double HeightAt(double PixelY) const;
	double CantY(double Cant) const;
	double CantFromY(double PixelY) const;
	double PixelsPerMeter() const { return PerMeter; }
	/** Top of rail in every pixel column from A to B, evaluated by the track itself. Station and height. */
	void Line(double A, double B, TArray<FVector2D>& Out) const;
	/** The whole track in length and height. Heights are stretched by the setting, or less if they would not fit. */
	void Fit();
	/** Not further out than twice the length of the track. */
	void Zoom(double PixelX, double Factor);
	void Pan(const FVector2D& Pixels);
	/** How much heights are stretched against lengths now. */
	double Exaggeration() const { return Stretch; }
	/** The part of the track that is shown stays, and its heights move to the middle. */
	void SetExaggeration(double Value);

	// Points
	TOptional<FHit> Pick(const FVector2D& Pixel) const;
	EPoints Kind() const { return Points; }
	const TArray<int32>& Selected() const { return Chosen; }
	bool IsSelected(EPoints Of, int32 Index) const { return Points == Of && Chosen.Contains(Index); }
	void Select(EPoints Of, const TArray<int32>& Indices);
	/** Ctrl adds or removes, Shift selects everything between. */
	void Click(const TOptional<FHit>& Hit, bool bCtrl, bool bShift);

	// Changes. All of them return false with the reason, which the draft shows as well.
	bool BeginDrag(const FHit& Hit, const FVector2D& Pixel);
	/** Several selected points move up and down together. bOnlyHeight: the station stays. */
	bool DragTo(const FVector2D& Pixel, bool bOnlyHeight, FText& Error);
	void EndDrag(bool bKeep);
	bool IsDragging() const { return Held.IsSet(); }

	bool Insert(EPoints Of, double Station, TOptional<double> Value, FText& Error);
	bool DeleteSelected(FText& Error);
	bool SetStation(double Station, FText& Error);
	/** Height with the route origin, or cant in metres for all selected cant points. */
	bool SetValue(double Value, FText& Error);
	bool Raise(double By, FText& Error);
	/** From the point before or to the point behind the single selected one. */
	bool SetGrade(bool bBefore, double Grade, FText& Error);
	/** Between the first and the last selected point; points in between go. Without Grade both heights stay. */
	bool SetGradeBetween(TOptional<double> Grade, FText& Error);
	bool SetCurves(TOptional<double> Length, TOptional<double> Radius, FText& Error);
	/** Proposes heights close to the terrain with the limits of the settings: between the first and the last selected point, or for the whole track. */
	bool Suggest(FText& Error);

	/** Unset if nothing is selected or the selected points have different values. */
	TOptional<double> SelectedStation() const;
	TOptional<double> SelectedValue() const;
	TOptional<double> SelectedGrade(bool bBefore) const;
	TOptional<double> GradeBetween() const;
	TOptional<double> SelectedCurve(bool bRadius) const;

private:
	double Bands() const { return FMath::Clamp(Size.Y * .42, 95., 142.); }
	bool Do(FRailwayTrackDraft::FChange One, FText& Error);
	void MeasureHeights();
	/** Keeps the track in sight. */
	void LimitView();
	std::vector<std::size_t> Indices() const;

	FName Id;
	Railway::Track::FTrackAlignmentDesc Data;
	std::shared_ptr<const Railway::Track::FTrackAlignment> Geometry;
	std::vector<Railway::Edit::FProfilePointInfo> Info;
	std::vector<double> Edges;
	FRailwayProfileTerrain Ground;
	double Offset = 0, CantScale = 0.1;
	uint32 DraftVersion = MAX_uint32, TracksVersion = MAX_uint32;
	FVector2D Size = FVector2D(800, 400);
	double First = 0, Middle = 0, PerMeter = 1, Stretch = 10;
	double Lowest = 0, Highest = 0;
	bool bFit = true, bTerrainData = false, bSeveral = false;
	EPoints Points = EPoints::Heights;
	TArray<int32> Chosen;
	TOptional<FHit> Held;
	FVector2D Grabbed = FVector2D::ZeroVector; // station and value from the mouse to the point
	double StartValue = 0;
	FDelegateHandle FilesHandle;
	bool bLookForData = true;
	FName DataRoute;
	TWeakObjectPtr<const URailwayTerrainCorridorAsset> Manifest;
};
