#pragma once

#include "Data/Navigation/VoxelLandNavigationTileResult.h"

struct FVoxelLandNavigationTileGeometry;

struct FVoxelLandNavigationJobResult
{
	FVoxelLandNavigationTileResult Result;
	TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe> Geometry;
	uint64 ConfigurationEpoch = 0;
	uint64 ContentKey = 0;
};
