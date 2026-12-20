#pragma once
#include "RailwayVisualCompiler.h"

Railway::Rendering::FCompiledTrackVisualPtr CompilePreviewVisual(const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
	Railway::Rendering::FRenderReport& OutReport, FRailwayResolvedVisualAssets& OutAssets, bool bDeriveCantWidth);
