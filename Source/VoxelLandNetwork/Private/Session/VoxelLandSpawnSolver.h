#pragma once

#include "CoreMinimal.h"

struct FVoxelLandSpawnProbe;
struct FVoxelLandCollisionWorldView;

class FVoxelLandSpawnSolver final
{
public:
	[[nodiscard]] static FBox GetLogicalBounds(const FVoxelLandSpawnProbe& Probe);
	[[nodiscard]] static bool FindClearSupport(
		const FVoxelLandSpawnProbe& Probe, const FVoxelLandCollisionWorldView& View, FTransform& OutTransform);
};
