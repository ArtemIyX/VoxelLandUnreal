#pragma once

#include "CoreMinimal.h"
#include "VoxelLandIrisDriverState.h"

class UWorld;

class FVoxelLandIrisDriverCheck final
{
public:
	static EVoxelLandIrisDriverState Probe(const UWorld& World, FString& OutMessage);
};
