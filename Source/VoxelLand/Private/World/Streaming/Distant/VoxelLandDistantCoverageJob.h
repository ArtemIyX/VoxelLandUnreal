#pragma once

#include "VoxelLandDistantCoverageRequest.h"
#include "VoxelLandDistantCoverageSnapshot.h"

class FVoxelLandDistantCoverageJob final
{
public:
	TArray<FVoxelLandDistantCoverageDraw> Foreground;
	TArray<FInt64Rect> ReadyDistant;
	FVoxelLandDistantCoverageRequest Request;
	TSharedPtr<TAtomic<uint64>, ESPMode::ThreadSafe> CurrentTicket;

	FVoxelLandDistantCoverageSnapshot::FPtr operator()() const;
};
