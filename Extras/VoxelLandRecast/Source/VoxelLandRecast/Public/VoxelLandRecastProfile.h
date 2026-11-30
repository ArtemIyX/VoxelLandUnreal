#pragma once

#include "CoreMinimal.h"

struct FVoxelLandRecastProfile
{
	double RadiusCm = 35.0;
	double HeightCm = 180.0;
	double StepHeightCm = 30.0;
	double MaxSlopeDegrees = 45.0;
	double CellSizeCm = 20.0;
	double CellHeightCm = 10.0;

	bool operator==(const FVoxelLandRecastProfile&) const = default;
};
