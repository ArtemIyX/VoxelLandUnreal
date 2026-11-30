#pragma once

#include "CoreMinimal.h"
#include "VoxelLandSurfaceSourceMode.generated.h"

UENUM()
enum class EVoxelLandSurfaceSourceMode : uint8
{
	Textures,
	UnrealMaterial UMETA(DisplayName = "Unreal Material"),
};
