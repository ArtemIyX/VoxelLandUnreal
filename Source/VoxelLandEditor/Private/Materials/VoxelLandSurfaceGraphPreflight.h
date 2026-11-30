#pragma once

#include "Materials/VoxelLandSurfaceCaptureChannels.h"

class UMaterialInterface;

class FVoxelLandSurfaceGraphPreflight final
{
public:
	[[nodiscard]] static bool Validate(
		UMaterialInterface& Material, EVoxelLandSurfaceCaptureChannels& Out, FText& Error);
};
