#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantCoverageRasterFrame
{
	FVector2D LogicalOriginCm = FVector2D::ZeroVector;
	FIntPoint Size = FIntPoint::ZeroValue;
	int32 CellSizeCm = 0;
};
