#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantCoverageInput
{
	FIntPoint Size = FIntPoint::ZeroValue;
	int32 CellSizeCm = 0;
	int32 FadeWidthCm = 0;
	TConstArrayView<uint8> Foreground;
	TConstArrayView<uint8> Distant;
};
