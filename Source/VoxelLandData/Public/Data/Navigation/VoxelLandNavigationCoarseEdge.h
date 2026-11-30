#pragma once

#include "CoreMinimal.h"

struct FVoxelLandNavigationCoarseEdge
{
	FIntPoint From = FIntPoint::ZeroValue;
	FIntPoint To = FIntPoint::ZeroValue;
	FVector3d StartCm = FVector3d::ZeroVector;
	FVector3d EndCm = FVector3d::ZeroVector;
	double BaseCost = 0.0;
};
