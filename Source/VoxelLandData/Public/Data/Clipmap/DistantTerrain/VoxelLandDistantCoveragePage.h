#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantCoveragePage
{
	FIntPoint Size = FIntPoint::ZeroValue;

	// R/G form the foreground and distant thresholds. B/A mark drawable coverage.
	TArray<FColor> Cells;
};
