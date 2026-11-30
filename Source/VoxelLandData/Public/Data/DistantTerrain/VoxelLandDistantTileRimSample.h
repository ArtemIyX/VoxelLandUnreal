#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileEdge.h"

struct FVoxelLandDistantTileRimSample
{
	EVoxelLandDistantTileEdge Edge = EVoxelLandDistantTileEdge::None;
	// Core cell along Y for an X edge, along X for a Y edge. Ascending logical coordinates.
	int32 CellAlongEdge = 0;
	FInt64Point PointCm = FInt64Point::ZeroValue;
	int32 HeightQ8 = 0;
	uint16 EncodedHeight = 0;
	FVector3f Normal = FVector3f::UpVector;

	bool operator==(const FVoxelLandDistantTileRimSample&) const = default;
};
