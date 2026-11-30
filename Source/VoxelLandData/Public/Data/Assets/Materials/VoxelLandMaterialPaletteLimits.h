#pragma once

#include "CoreTypes.h"

struct FVoxelLandMaterialPaletteLimits
{
	static constexpr int32 LegacySlots = 32;
	static constexpr int32 MaxSlots = 128;
	static constexpr int32 MetadataRows = 2;
	static constexpr int64 MetadataBytes = MaxSlots * MetadataRows * 4 * sizeof(float);
};
