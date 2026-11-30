#pragma once

#include "VoxelLandDistantCoverageDraw.h"
#include "Math/IntRect.h"

struct FVoxelLandDistantCoverageRequest
{
	// Only accepted drawable terrain belongs here. Curtains and planned keys do not describe coverage.
	TConstArrayView<FVoxelLandDistantCoverageDraw> ForegroundDraws;
	// Bounds are the actual clipped XY footprints of far pages that can draw.
	TConstArrayView<FInt64Rect> ReadyDistantPages;
	FVector2D LogicalViewCm = FVector2D::ZeroVector;
	double NearRadiusCm = 300000.0;
	int32 CoarseGuardCm = 102400;
	int32 FadeWidthCm = 7500;
	uint64 Ticket = 0;
	FVector2D LogicalHeightRangeCm = FVector2D::ZeroVector;
};
