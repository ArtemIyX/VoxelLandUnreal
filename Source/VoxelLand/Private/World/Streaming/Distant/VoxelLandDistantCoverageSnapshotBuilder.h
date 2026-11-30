#pragma once

#include "VoxelLandDistantCoverageSnapshot.h"

struct FVoxelLandDistantCoverageRequest;

class FVoxelLandDistantCoverageSnapshotBuilder final
{
public:
	// Sized for a four-byte mask below the 768 KiB frame upload allowance.
	static constexpr int32 MaxAxis = 440;

	// Cancellation or invalid frame settings preserve the previous output.
	[[nodiscard]] static bool Build(const FVoxelLandDistantCoverageRequest& Request,
		FVoxelLandDistantCoverageSnapshot::FPtr& Out, TFunctionRef<bool()> IsCancelled);
};
