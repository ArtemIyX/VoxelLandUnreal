#pragma once

#include "CoreMinimal.h"

struct FVoxelLandNavigationTraversalSettings
{
	int32 ProbeSpacingCells = 2;
	double MinRiseCm = 45.0;
	double MaxRiseCm = 350.0;
	int32 MaxCandidates = 512;
};
