#pragma once
#include "RailwayVisualCompiler.h"

Railway::Rendering::FCompiledTrackVisualPtr CompilePreviewVisual(const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
	Railway::Rendering::FRenderReport& OutReport, FRailwayResolvedVisualAssets& OutAssets, bool bDeriveCantWidth);

void AddVisualDependencies(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Selected, TArray<FSoftObjectPath>& Paths);
