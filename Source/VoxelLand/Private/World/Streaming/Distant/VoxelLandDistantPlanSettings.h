#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantPlanSettings
{
	static constexpr int32 MaxTiles = 448;
	static constexpr int32 MaxVisitedTiles = 4096;
	static constexpr int64 MaxRadiusCm = 1600000;
	static constexpr int32 BaseSpacingCm = 3200;

	int64 NearRadiusCm = 300000;
	int64 FarRadiusCm = 900000;
	uint8 RingCount = 3;
	int32 NormalStepCm = 100;
	uint64 SourceRevision = 0;
};
