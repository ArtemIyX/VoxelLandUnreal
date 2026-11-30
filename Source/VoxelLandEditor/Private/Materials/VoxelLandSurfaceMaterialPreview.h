#pragma once

#include "CoreMinimal.h"

class UVoxelLandSurfaceMaterial;

class FVoxelLandSurfaceMaterialPreview final
{
public:
	[[nodiscard]] static bool Open(const UVoxelLandSurfaceMaterial& Surface, FText& Error);
};
