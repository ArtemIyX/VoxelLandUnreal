#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileAppearance.h"

struct FVoxelLandDistantStreamCacheEntry
{
	FVoxelLandDistantTileGeometry::FPtr Geometry;
	FVoxelLandDistantTileAppearance::FPtr Appearance;
	uint64 Touch = 0;
	uint64 FailedAppearanceRevision = 0;
	bool bGeometryFailed = false;

	bool IsTerminalFailure(uint64 AppearanceRevision) const
	{
		return bGeometryFailed || (FailedAppearanceRevision != 0 && FailedAppearanceRevision == AppearanceRevision);
	}

	int64 GetAllocatedSize() const;
};
