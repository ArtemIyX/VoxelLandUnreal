#pragma once

#include "CoreMinimal.h"

struct FVoxelLandNavigationCoarseNode
{
	FVector3d AnchorCm = FVector3d::ZeroVector;
	bool bHasSurface = false;
};
