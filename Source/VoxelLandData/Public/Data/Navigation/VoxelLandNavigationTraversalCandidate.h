#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationTraversalType.h"

struct FVoxelLandNavigationTraversalCandidate
{
	uint64 Id = 0;
	FVector3d StartCm = FVector3d::ZeroVector;
	FVector3d EndCm = FVector3d::ZeroVector;
	EVoxelLandNavigationTraversalType Type = EVoxelLandNavigationTraversalType::Drop;
};
