#pragma once

#include "CoreMinimal.h"
#include "Data/Field/Chunks/VoxelLandChunkKey.h"
#include "Data/Navigation/VoxelLandNavigationTileStatus.h"

struct FVoxelLandNavigationTileResult
{
	EVoxelLandNavigationTileStatus Status = EVoxelLandNavigationTileStatus::Failed;
	FString Error;
	TOptional<FVoxelLandChunkKey> MissingSourceKey;
};
