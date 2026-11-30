#pragma once

#include "CoreTypes.h"

enum class EVoxelLandNavigationRouteStatus : uint8
{
	Complete,
	PendingTiles,
	WindowLimit,
	SearchLimit,
	Unreachable,
	Invalid
};
