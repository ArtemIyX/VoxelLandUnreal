#pragma once

#include "CoreMinimal.h"

struct FVoxelLandSurfaceCaptureImage
{
	FIntPoint Size = FIntPoint::ZeroValue;
	TArray<FColor> Pixels;
	bool bIsLinear = true;
};
