#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationRouteStatus.h"

struct FVoxelLandNavigationRoute
{
	TArray<FIntPoint> Cells;
	TArray<FIntPoint> PendingTiles;
	EVoxelLandNavigationRouteStatus Status = EVoxelLandNavigationRouteStatus::Invalid;
	int32 Expansions = 0;
	uint64 CostRevision = 0;
};
