#pragma once

#include "CoreMinimal.h"

enum class EVoxelLandDistantTileEdge : uint8
{
	None = 0,
	NegativeX = 1 << 0,
	PositiveX = 1 << 1,
	NegativeY = 1 << 2,
	PositiveY = 1 << 3,
	All = NegativeX | PositiveX | NegativeY | PositiveY,
};
ENUM_CLASS_FLAGS(EVoxelLandDistantTileEdge);
