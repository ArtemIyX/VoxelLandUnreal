#pragma once

#include "Async/Future.h"
#include "Data/Navigation/VoxelLandNavigationTileLayout.h"
#include "VoxelLandNavigationJobResult.h"

class FVoxelLandNavigationCancellation;

struct FVoxelLandNavigationTileRecord
{
	FVoxelLandNavigationTileLayout Layout;
	TArray<FVoxelLandChunkKey> SourceKeys;
	FGuid Lease;
	int32 OwnerCount = 0;
	int32 Priority = 0;
	uint64 QueuedAtTick = 0;
	FVoxelLandNavigationTileResult Result = {EVoxelLandNavigationTileStatus::Pending, {}, {}};
	TSharedPtr<FVoxelLandNavigationCancellation, ESPMode::ThreadSafe> Cancellation;
	TFuture<FVoxelLandNavigationJobResult> Job;
	TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe> Geometry;
	int64 GeometryBytes = 0;
	int64 RequiredGeometryAllowance = 0;
};
