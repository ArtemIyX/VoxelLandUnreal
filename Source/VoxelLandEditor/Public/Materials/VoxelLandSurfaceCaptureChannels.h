#pragma once

#include "CoreMinimal.h"

enum class EVoxelLandSurfaceCaptureChannels : uint8
{
	None = 0,
	BaseColor = 1 << 0,
	Normal = 1 << 1,
	Occlusion = 1 << 2,
	Roughness = 1 << 3,
	Metallic = 1 << 4,
};
ENUM_CLASS_FLAGS(EVoxelLandSurfaceCaptureChannels);
