#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileRequest.h"
#include "VoxelLandDistantPlanSettings.h"

class FVoxelLandM4HeightGrid;

class FVoxelLandDistantTilePlan final
{
public:
	static bool TrySnap(const FVector& LogicalView, FInt64Point& OutAnchorCm);
	static bool Build(const FInt64Point& AnchorCm, const FVoxelLandDistantPlanSettings& Settings,
		const FVoxelLandM4HeightGrid* FiniteGrid, TArray<FVoxelLandDistantTileRequest>& Out);
};
