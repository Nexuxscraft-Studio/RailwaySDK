#include "RailwayVisualCompiler.h"
#include "PreviewVisualCompiler.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include <bit>

Railway::Rendering::FRailProfileDesc DescribeRailProfile(const URailwayRailProfileDefinition& Profile)
{
	Railway::Rendering::FRailProfileDesc Result;
	Result.Id = TCHAR_TO_UTF8(*Profile.DefinitionId.ToString());
	Result.RegionCount = static_cast<uint16>(Profile.MaterialRegionNames.Num());
	for (FName Name : Profile.MaterialRegionNames)
		Result.Regions.emplace_back(TCHAR_TO_UTF8(*Name.ToString()));
	Result.bSynthetic = Profile.Provenance.bSynthetic;
	Result.Source = TCHAR_TO_UTF8(*Profile.Provenance.Source);
	Result.License = TCHAR_TO_UTF8(*Profile.Provenance.License);
	Result.Validity = TCHAR_TO_UTF8(*Profile.Provenance.ValidityRange);
	Result.Notes = TCHAR_TO_UTF8(*Profile.Provenance.Notes);
	for (const auto& Lod : Profile.Lods)
	{
		auto& Outline = Result.Lods.emplace_back();
		Result.LodMaxDeviation.push_back(Lod.MaxDeviationMeters);
		for (const auto& Point : Lod.Outline)
			Outline.push_back({Point.PositionMeters.X, Point.PositionMeters.Y,
				static_cast<Railway::Rendering::EProfileEdge>(Point.Edge), Point.MaterialRegion});
	}
	return Result;
}

Railway::Rendering::FTrackbedSectionDesc DescribeTrackbed(const URailwayTrackbedDefinition& Bed)
{
	Railway::Rendering::FTrackbedSectionDesc Result;
	Result.bSleeperBottomDatum = Bed.Datum == ERailwayTrackbedDatum::SleeperBottom;
	Result.TileAlong = Bed.TileLengthAlongMeters;
	Result.TileAcross = Bed.TileLengthAcrossMeters;
	Result.RegionCount = static_cast<uint16>(Bed.MaterialRegionNames.Num());
	Result.SideDepth = Bed.SideDepthMeters();
	Result.bBallast = Bed.Form == ERailwayTrackbedForm::Ballast;
	for (const auto& Point : Bed.MakeTopSurface())
		Result.TopSurface.push_back({Point.PositionMeters.X, Point.PositionMeters.Y,
			static_cast<Railway::Rendering::EAnchor>(Point.Anchor), static_cast<Railway::Rendering::EProfileEdge>(Point.Edge), Point.MaterialRegion});
	return Result;
}

namespace
{
// Hash scalar values individually so padding and allocation addresses never participate.
struct FVisualHash
{
	uint64 Value = 14695981039346656037ull;

	template<class... T>
	void Add(T... Values)
	{
		auto Scalar = [this](auto X)
		{
			for (auto Byte : std::bit_cast<std::array<uint8, sizeof(X)>>(X))
				Value = (Value ^ Byte) * 1099511628211ull;
		};
		(Scalar(Values), ...);
	}

	void Section(const Railway::Rendering::FCompiledSection& S)
	{
		Add(S.bClosed, S.bBallast, S.EndRegion, S.Perimeter, S.MaxRadius, S.Area, S.Ring.size());
		for (const auto& P : S.Ring)
			Add(P.ProfileVertex, P.W, P.Z, P.NU, P.NV, P.DU, P.DV, P.Perimeter, P.Region, P.Anchor);
		Add(S.Strips.size());
		for (const auto& E : S.Strips)
			Add(E.Out, E.In, E.Region);
		Add(S.CapTriangles.size());
		for (const auto& T : S.CapTriangles)
			Add(T[0], T[1], T[2]);
	}

	void Instance(const Railway::Rendering::FInstanceAssetDesc& I)
	{
		Add(I.AssetSlot);
		for (double X : I.AnchorOffset) Add(X);
		for (double X : I.AssetToTrack) Add(X);
	}

	uint64 Compute(const Railway::Rendering::FCompiledTrackVisual& V)
	{
		const auto& S = V.Settings;
		Add(V.Gauge.Gauge, V.Gauge.MeasurementDepth, V.Gauge.CantReferenceWidth,
			S.PositionScale, S.MaxStationsPerChunk, S.RailWidthWarn, S.RailWidthError,
			S.Chunks.TargetLength, S.Chunks.SnapDistance, S.Chunks.OriginGrid, S.Chunks.MaxVerticesPerChunk, S.Lods.size());
		for (const auto& L : S.Lods)
			Add(L.ChordError, L.FrameAngle, L.MaxSpacing, L.MinSpacing, L.MaxDepth);
		Add(V.RailMesh.has_value(), V.RailTileAlong, V.RailTileAcross);
		if (V.RailMesh)
		{
			const auto& M = V.RailMesh->Mesh;
			Add(M.SourceHash, M.SegmentLength, M.Repeat, M.PhaseOffset, M.MaxStretch, M.UvMode,
				M.TrackDistanceTile, M.UvSpanTiles, M.NormalMode, M.bGaugeExplicit, M.GaugeSlice,
				M.GaugeFaceLateral, M.MinStretch, M.MaxStretchRatio, V.RailMesh->Inclination,
				V.RailMesh->OriginLateral, V.RailMesh->SeatDepth);
		}
		else
		{
			Add(V.Rail->OriginLateral, V.Rail->SeatDepth, V.Rail->FootCentreLateral, V.Rail->Lods.size());
			for (const auto& L : V.Rail->Lods) Section(L);
		}
		Add(V.Trackbed.has_value(), V.Sleepers.has_value());
		if (V.Trackbed)
		{
			Add(V.TrackbedMaterialBase, V.Trackbed->TileAlong, V.Trackbed->TileAcross);
			Section(*V.Trackbed);
		}
		if (V.Sleepers)
		{
			Add(V.Sleepers->Spacing, V.Sleepers->GridOffset, V.Sleepers->Height, V.Sleepers->Length, V.Sleepers->Width, V.Sleepers->Seed, V.Sleepers->Variants.size());
			for (const auto& I : V.Sleepers->Variants) Instance(I);
		}
		Add(V.Fasteners.size());
		for (const auto& F : V.Fasteners)
		{
			Instance(F.Asset);
			Add(F.bMirrorLeft, F.SeatOffsets.size());
			for (const auto& P : F.SeatOffsets) Add(P[0], P[1]);
		}
		return Value;
	}
};

struct FVisualResolver
{
	Railway::Rendering::FRenderReport& Report;
	FRailwayResolvedVisualAssets Assets;

	void Error(const FString& Field)
	{
		Report.Issues.push_back({Railway::Rendering::ERenderIssueSeverity::Error, Railway::Rendering::ERenderIssueCode::InvalidSettings, 0, 0, 0, TCHAR_TO_UTF8(*Field)});
	}

	template<class T>
	bool Validate(const T* Definition, const FString& Path)
	{
		if (!IsValid(Definition))
		{
			Error(Path + TEXT(" missing or unresolved"));
			return false;
		}
		TArray<FText> Errors;
		Definition->Validate(Errors);
		for (const auto& Message : Errors)
			Error(Path + TEXT(".") + Message.ToString());
		if (Definition->Provenance.bSynthetic)
		{
			static TSet<FName> Logged;
			if (!Logged.Contains(Definition->DefinitionId))
			{
				Logged.Add(Definition->DefinitionId);
				UE_LOG(LogTemp, Display, TEXT("RailwayRendering synthetic definition %s"), *Definition->DefinitionId.ToString());
			}
		}
		return Errors.IsEmpty();
	}

	void Material(const TSoftObjectPtr<UMaterialInterface>& Ref, const FString& Field)
	{
		auto* Loaded = Ref.LoadSynchronous();
		if (!Ref.IsNull() && !Loaded) Error(Field + TEXT(" unresolved"));
		Assets.Materials.Add(Loaded);
	}

	Railway::Rendering::FInstanceAssetDesc Instance(const TSoftObjectPtr<UStaticMesh>& Ref, FVector Anchor, FRotator Rotation, const FString& Field)
	{
		auto* Mesh = Ref.LoadSynchronous();
		if (!Mesh) Error(Field + TEXT(" unresolved"));
		const auto Q = Rotation.Quaternion();
		return {static_cast<uint32>(Assets.Meshes.Add(Mesh)), {Anchor.X, Anchor.Y, Anchor.Z}, {Q.X, Q.Y, Q.Z, Q.W}};
	}
};
}

Railway::Rendering::FCompiledTrackVisualPtr CompileTrackVisual(const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
	Railway::Rendering::FRenderReport& OutReport, FRailwayResolvedVisualAssets& OutAssets)
{
	return CompilePreviewVisual(Visual, Gauge, OutReport, OutAssets, false);
}

Railway::Rendering::FCompiledTrackVisualPtr CompilePreviewVisual(const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
	Railway::Rendering::FRenderReport& OutReport, FRailwayResolvedVisualAssets& OutAssets, bool bDeriveCantWidth)
{
	check(IsInGameThread());
	OutAssets = {};
	OutReport = {};
	FVisualResolver Resolver{OutReport, {}};
	if (!Resolver.Validate(Visual, TEXT("Visual"))) return {};
	if (!Visual->AcceptsGauge(Gauge.Gauge))
	{
		OutReport.Issues.push_back({Railway::Rendering::ERenderIssueSeverity::Error, Railway::Rendering::ERenderIssueCode::GaugeSourceMismatch,
			0, Gauge.Gauge, Visual->NominalGaugeMeters, "Visual.NominalGaugeMeters"});
		return {};
	}
	auto Result = std::make_shared<Railway::Rendering::FCompiledTrackVisual>();
	Result->Gauge = Gauge;
	if (Visual->RailGeometryMode == ERailwayRailGeometryMode::ProceduralProfile)
	{
		Result->RailTileAlong = Visual->RailTileAlongMeters;
		Result->RailTileAcross = Visual->RailTileAcrossMeters;
	}
	const auto& Input = Visual->RenderSettings;
	auto& Settings = Result->Settings;
	Settings.Chunks = {Input.ChunkTargetLength, Input.ChunkSnapDistance, Input.ChunkOriginGrid,
		static_cast<uint32>(Input.MaxVerticesPerChunk)};
	Settings.MaxStationsPerChunk = Input.MaxStationsPerChunk;
	Settings.PositionScale = 100;
	Settings.RailWidthWarn = Visual->MaxRailWidthMismatchMeters;
	Settings.RailWidthError = Visual->MaxRailWidthErrorMeters;
	Resolver.Assets.LodScreenSizes = Input.LodScreenSizes;
	Settings.Lods.clear();
	std::vector<double> Tolerances;
	for (const auto& L : Input.Lods)
	{
		Tolerances.push_back(L.ChordErrorMeters);
		Settings.Lods.push_back({L.ChordErrorMeters, FMath::DegreesToRadians(L.FrameAngleDegrees),
			L.MaxSpacingMeters, L.MinSpacingMeters, L.MaxDepth});
	}
	const Railway::Rendering::FRailInstallDesc Install{Visual->RailInclinationRadians, Visual->SeatPadThicknessMeters,
		Settings.RailWidthWarn, Settings.RailWidthError, bDeriveCantWidth};
	if (Visual->RailGeometryMode == ERailwayRailGeometryMode::CustomStaticMesh)
	{
		using namespace Railway::Rendering;
		const auto* Asset = Visual->RailMesh.LoadSynchronous();
		auto Reject = [&](ERenderIssueCode Code)
		{
			OutReport.Issues.push_back({ERenderIssueSeverity::Error, Code, 0, 0, 0, "RailMesh"});
			return FCompiledTrackVisualPtr{};
		};
		if (!Asset) return Reject(ERenderIssueCode::RailMeshMissing);
		const auto& Data = Asset->Compiled;
		if (Data.Lods.IsEmpty()) return Reject(ERenderIssueCode::RailMeshNotConverted);
		if (Asset->CompiledFormatVersion != 1) return Reject(ERenderIssueCode::UnsupportedFormatVersion);
		if (!Resolver.Validate(Asset, TEXT("RailMesh"))) return {};
		if (Data.MaterialSlotNames.Num() != Data.MaterialSlotDefaults.Num())
			return Reject(ERenderIssueCode::CompiledDataInvalid);
		FRailMeshDesc Desc;
		Desc.Id = TCHAR_TO_UTF8(*Asset->DefinitionId.ToString());
		Desc.SegmentLength = Data.SegmentLength;
		Desc.Repeat = static_cast<ERailMeshRepeat>(Asset->RepeatMode);
		Desc.PhaseOffset = Asset->SegmentPhaseOffsetMeters;
		Desc.MaxStretch = Asset->MaxSegmentStretchRatio;
		Desc.UvMode = static_cast<ERailMeshUv>(Asset->UvMode);
		Desc.TrackDistanceTile = Asset->TrackDistanceTileLengthMeters;
		Desc.UvSpanTiles = Data.UvSpanTiles;
		Desc.NormalMode = static_cast<ERailMeshNormals>(Asset->NormalMode);
		Desc.bGaugeExplicit = Asset->GaugeAnchorMode == ERailwayRailMeshGaugeAnchor::Explicit;
		Desc.GaugeSlice = Asset->GaugeReferenceSliceFraction;
		Desc.GaugeFaceLateral = Asset->GaugeFaceLateralMeters;
		Desc.MinStretch = Asset->MinLongitudinalStretchRatio;
		Desc.MaxStretchRatio = Asset->MaxLongitudinalStretchRatio;
		FVisualHash Payload;
		Payload.Add(Asset->ConverterVersion, Asset->CompiledFormatVersion);
		for (TCHAR Digit : Asset->CompiledDataHash) Payload.Add(Digit);
		Desc.SourceHash = Payload.Value;
		for (float X : Data.SourceSlices) Desc.SourceSlices.push_back(X);
		for (const auto& Lod : Data.Lods)
		{
			auto& L = Desc.Lods.emplace_back();
			for (auto P : Lod.Positions) L.Positions.push_back({P.X,P.Y,P.Z});
			for (auto N : Lod.Normals) L.Normals.push_back({N.X,N.Y,N.Z});
			for (auto T : Lod.TangentsAndSigns) L.TangentsAndSigns.push_back({T.X,T.Y,T.Z,T.W});
			for (const auto* Channel : {&Lod.UV0, &Lod.UV1, &Lod.UV2})
			{
				if (Channel->IsEmpty()) continue;
				auto& U = L.Uvs.emplace_back();
				for (auto P : *Channel) U.push_back({P.X,P.Y});
			}
			for (auto C : Lod.Colors) L.Colors.push_back({C.R,C.G,C.B,C.A});
			for (auto Flag : Lod.SeamFlags) L.SeamFlags.push_back(Flag);
			for (auto Index : Lod.Indices) L.Indices.push_back(Index);
			for (auto Section : Lod.Sections)
			{
				if (Section.SlotIndex > MAX_uint16 || !Data.MaterialSlotNames.IsValidIndex(int32(Section.SlotIndex)))
					return Reject(ERenderIssueCode::CompiledDataInvalid);
				L.Sections.push_back({Section.FirstIndex,Section.IndexCount,uint16(Section.SlotIndex)});
			}
		}
		if (CompileRailMesh(Desc, Install, Gauge, Result->RailMesh.emplace(), OutReport) != ERenderStatus::Ok) return {};
		for (int32 I = 0; I < Data.MaterialSlotNames.Num(); ++I)
		{
			const FName Slot = Data.MaterialSlotNames[I];
			const auto* Override = Visual->RailMeshMaterials.Find(Slot);
			Resolver.Material(Override && !Override->IsNull() ? *Override : Data.MaterialSlotDefaults[I], TEXT("RailMeshMaterials.") + Slot.ToString());
		}
		for (const auto& Pair : Visual->RailMeshMaterials)
			if (!Data.MaterialSlotNames.Contains(Pair.Key))
				OutReport.Issues.push_back({ERenderIssueSeverity::Warning, ERenderIssueCode::RailMeshMaterialKeyUnknown,
					0, 0, 0, TCHAR_TO_UTF8(*Pair.Key.ToString())});
	}
	else
	{
		const auto* Profile = Visual->RailProfile.LoadSynchronous();
		if (!Resolver.Validate(Profile, TEXT("RailProfile"))) return {};
		if (Railway::Rendering::CompileRailProfile(DescribeRailProfile(*Profile), Install, Gauge, Tolerances, Result->Rail.emplace(), OutReport)
			!= Railway::Rendering::ERenderStatus::Ok) return {};

		for (const auto& Pair : Visual->RailMaterials)
			if (!Profile->MaterialRegionNames.Contains(Pair.Key) || Pair.Value.IsNull())
				Resolver.Error(TEXT("RailMaterials invalid region or reference ") + Pair.Key.ToString());
		for (FName Name : Profile->MaterialRegionNames)
			Resolver.Material(Visual->RailMaterials.FindRef(Name), TEXT("RailMaterials.") + Name.ToString());
	}

	if (bDeriveCantWidth)
		Result->Gauge.CantReferenceWidth = 2 * (Result->Rail ? Result->Rail->OriginLateral : Result->RailMesh->OriginLateral);

	const auto* Sleeper = Visual->Sleeper.LoadSynchronous();
	if (!Visual->Sleeper.IsNull())
	{
		if (!Resolver.Validate(Sleeper, TEXT("Sleeper"))) return {};
		auto& Layout = Result->Sleepers.emplace();
		Layout.Length = Sleeper->NominalLengthMeters;
		Layout.Width = Sleeper->NominalWidthMeters;
		Layout.Height = Sleeper->NominalHeightMeters;
		Layout.Spacing = Visual->SleeperSpacingMeters;
		Layout.GridOffset = Visual->SleeperGridOffsetMeters;
		for (int32 I = 0; I < Sleeper->Meshes.Num(); ++I)
			Layout.Variants.push_back(Resolver.Instance(Sleeper->Meshes[I], Sleeper->AnchorOffsetMeters,
				Sleeper->AssetToTrackRotation, FString::Printf(TEXT("Sleeper.Meshes[%d]"), I)));
		for (int32 I = 0; I < Visual->Fasteners.Num(); ++I)
		{
			const auto* Clip = Visual->Fasteners[I].LoadSynchronous();
			const FString Path = FString::Printf(TEXT("Fasteners[%d]"), I);
			if (!Resolver.Validate(Clip, Path)) return {};
			const auto Instance = Resolver.Instance(Clip->Mesh, Clip->AnchorOffsetMeters, Clip->AssetToTrackRotation, Path + TEXT(".Mesh"));
			if (Sleeper->bIncludesFasteners) continue;
			auto& Fastener = Result->Fasteners.emplace_back();
			Fastener.Asset = Instance;
			Fastener.bMirrorLeft = Clip->bMirrorForLeftRail;
			for (const auto& P : Clip->SeatOffsetsMeters)
				Fastener.SeatOffsets.push_back({P.X, P.Y});
		}
	}
	if (!Visual->Trackbed.IsNull())
	{
		const auto* Bed = Visual->Trackbed.LoadSynchronous();
		if (!Resolver.Validate(Bed, TEXT("Trackbed"))) return {};
		const int32 RailSlots = Resolver.Assets.Materials.Num();
		if (RailSlots > MAX_uint16 || Bed->MaterialRegionNames.Num() > MAX_uint16 + 1 - RailSlots)
		{
			Resolver.Error(TEXT("Trackbed material slots exceed the combined mesh limit"));
			return {};
		}
		Result->TrackbedMaterialBase = static_cast<uint16>(RailSlots);
		if (!Sleeper && Bed->Datum == ERailwayTrackbedDatum::SleeperBottom)
		{
			Resolver.Error(TEXT("Trackbed.Datum SleeperBottom requires Sleeper"));
			return {};
		}
		if (Railway::Rendering::CompileTrackbed(DescribeTrackbed(*Bed), (Result->RailMesh ? Result->RailMesh->SeatDepth : Result->Rail->SeatDepth), Sleeper ? Sleeper->NominalHeightMeters : 0,
			Result->Trackbed.emplace(), OutReport) != Railway::Rendering::ERenderStatus::Ok) return {};
		for (int32 I = 0; I < Bed->MaterialRegionNames.Num(); ++I)
		{
			if (Bed->Materials.IsEmpty()) Resolver.Assets.Materials.Add(nullptr);
			else Resolver.Material(Bed->Materials[I], FString::Printf(TEXT("Trackbed.Materials[%d]"), I));
		}
	}
	if (Sleeper)
	{
		Resolver.Assets.SleeperMaterialIndex = Resolver.Assets.Materials.Num();
		Resolver.Material(Sleeper->MaterialOverride, TEXT("Sleeper.MaterialOverride"));
	}
	// Append after all geometry slots so their indices remain stable.
	for (int32 I = 0; I < int32(Result->Fasteners.size()); ++I)
	{
		const auto AssetSlot = Result->Fasteners[I].Asset.AssetSlot;
		const auto* Mesh = Resolver.Assets.Meshes[AssetSlot].Get();
		if (!Mesh) continue;
		for (const auto& Pair : Visual->Fasteners[I]->MaterialOverrides)
		{
			if (Pair.Value.IsNull()) continue;
			const FString Field = FString::Printf(TEXT("Fasteners[%d].MaterialOverrides.%s"), I, *Pair.Key.ToString());
			const int32 Slot = Mesh->GetMaterialIndex(Pair.Key);
			if (Slot == INDEX_NONE)
			{
				Resolver.Error(Field + TEXT(" unknown slot"));
				continue;
			}
			Resolver.Assets.FastenerOverrides.FindOrAdd(AssetSlot).Add(Slot, Resolver.Assets.Materials.Num());
			Resolver.Material(Pair.Value, Field);
		}
	}
	// RR-D07 retains usable geometry for a width error. Consumers must inspect the report.
	for (const auto& Issue : OutReport.Issues)
		if (Issue.Severity == Railway::Rendering::ERenderIssueSeverity::Error && Issue.Code != Railway::Rendering::ERenderIssueCode::RailWidthMismatch)
			return {};
	Result->ContentHash = FVisualHash{}.Compute(*Result);
	OutAssets = MoveTemp(Resolver.Assets);
	return Result;
}

bool FitsTrackVisual(const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
	double& OutRailCentres, Railway::Rendering::FRenderReport& OutReport)
{
	FRailwayResolvedVisualAssets Assets;
	const bool bDerive = Gauge.CantReferenceWidth <= 0;
	auto Used = Gauge;
	if (bDerive) Used.CantReferenceWidth = Gauge.Gauge; // the compiler wants a positive value and replaces it
	const auto Compiled = Visual ? CompilePreviewVisual(Visual, Used, OutReport, Assets, bDerive) : nullptr;
	if (!Compiled || OutReport.HasErrors()) return false;
	OutRailCentres = 2 * (Compiled->RailMesh ? Compiled->RailMesh->OriginLateral : Compiled->Rail->OriginLateral);
	return true;
}
