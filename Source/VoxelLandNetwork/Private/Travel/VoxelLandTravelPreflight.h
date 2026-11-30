#pragma once

#include "CoreMinimal.h"

struct FVoxelLandTravelRecord;

class FVoxelLandTravelPreflight final
{
public:
	[[nodiscard]] static bool Resolve(FVoxelLandTravelRecord& Record, FString& OutError);
};
