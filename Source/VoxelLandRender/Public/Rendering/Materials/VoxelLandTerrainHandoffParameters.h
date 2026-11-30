#pragma once

#include "CoreMinimal.h"

class FVoxelLandTerrainHandoffParameters final
{
public:
	static constexpr int32 ShaderVersion = 1;
	inline static const FName Mask = FName(TEXT("TerrainHandoffMask"));
};
