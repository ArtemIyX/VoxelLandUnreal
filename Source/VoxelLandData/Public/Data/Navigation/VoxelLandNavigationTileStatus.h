#pragma once

#include "CoreTypes.h"

enum class EVoxelLandNavigationTileStatus : uint8
{
	Pending,
	Ready,
	ReadyEmpty,
	OutsideDomain,
	UnsupportedResolution,
	BudgetRefused,
	Failed,
	Cancelled,
	Stale
};
