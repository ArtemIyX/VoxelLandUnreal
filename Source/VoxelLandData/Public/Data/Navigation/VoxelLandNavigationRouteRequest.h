#pragma once

#include "CoreMinimal.h"

struct FVoxelLandNavigationRouteRequest
{
	FIntPoint Start = FIntPoint::ZeroValue;
	FIntPoint Goal = FIntPoint::ZeroValue;
	FIntRect Window;
	TOptional<FIntRect> FiniteDomain;
	int32 MaxExpansions = 256;
	int32 MaxPendingTiles = 16;
	double MaxSlopeDegrees = 45.0;
	uint64 CostRevision = 0;
};
