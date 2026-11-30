#pragma once

#include "Data/Navigation/VoxelLandNavigationTileLayout.h"
#include "VoxelLandNavigationJobResult.h"

class FVoxelLandCollisionField;
class FVoxelLandNavigationCancellation;

class FVoxelLandNavigationWorker final
{
public:
	FVoxelLandNavigationWorker(TSharedRef<const FVoxelLandCollisionField, ESPMode::ThreadSafe> InField,
		FVoxelLandNavigationTileLayout InLayout,
		TSharedRef<FVoxelLandNavigationCancellation, ESPMode::ThreadSafe> InCancellation, uint64 InEpoch);

	FVoxelLandNavigationJobResult operator()() const;

private:
	TSharedRef<const FVoxelLandCollisionField, ESPMode::ThreadSafe> Field;
	FVoxelLandNavigationTileLayout Layout;
	TSharedRef<FVoxelLandNavigationCancellation, ESPMode::ThreadSafe> Cancellation;
	uint64 ConfigurationEpoch;
};
