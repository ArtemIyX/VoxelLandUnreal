#pragma once

#include "CoreTypes.h"

enum class EVoxelLandCollisionFootprintReadiness : uint8
{
	MissingLease,
	Pending,
	Ready,
	Failed
};
