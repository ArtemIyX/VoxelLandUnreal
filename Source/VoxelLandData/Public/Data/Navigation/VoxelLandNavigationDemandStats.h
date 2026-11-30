#pragma once

#include "CoreTypes.h"

struct FVoxelLandNavigationDemandStats
{
	int32 Consumers = 0;
	int32 RequestedTiles = 0;
	int32 PendingTiles = 0;
	int32 ActiveJobs = 0;
	int32 ReadyTiles = 0;
	int32 PinnedLeases = 0;
	int32 UniqueSourceChunks = 0;
	// Cache-owned geometry. Shared handles retained by consumers have a separate lifetime.
	int64 RetainedGeometryBytes = 0;
	uint64 WorkerStarts = 0;
	uint64 PublishedTiles = 0;
	uint64 StaleResults = 0;
	uint64 CancelledJobs = 0;
	uint64 BudgetRefusals = 0;
};
