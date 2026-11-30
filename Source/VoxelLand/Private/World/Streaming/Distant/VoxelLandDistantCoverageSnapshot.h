#pragma once

#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoveragePage.h"
#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoverageRasterFrame.h"

struct FVoxelLandDistantCoverageSnapshot
{
	using FPtr = TSharedPtr<const FVoxelLandDistantCoverageSnapshot, ESPMode::ThreadSafe>;

	FVoxelLandDistantCoverageRasterFrame Frame;
	FVoxelLandDistantCoveragePage Page;
	uint64 Ticket = 0;
	FVector2D LogicalHeightRangeCm = FVector2D::ZeroVector;
	int32 UnprovedForegroundDraws = 0;
};
