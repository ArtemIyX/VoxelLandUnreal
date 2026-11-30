#pragma once

#include "CoreMinimal.h"
#include "VoxelLandSurfaceHeightMode.generated.h"

UENUM()
enum class EVoxelLandSurfaceHeightMode : uint8
{
	Constant UMETA(DisplayName = "Constant Height"),
	Texture UMETA(DisplayName = "Height Texture"),
};
