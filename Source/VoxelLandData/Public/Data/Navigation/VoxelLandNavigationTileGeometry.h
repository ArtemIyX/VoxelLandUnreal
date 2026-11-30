#pragma once

#include "Data/Navigation/VoxelLandNavigationTileLayout.h"

struct FVoxelLandNavigationTileGeometry
{
	FVoxelLandNavigationTileLayout Layout;
	// Coordinates are tile-local in QuantizationUnitsPerCell per LOD 0 cell.
	TArray<FIntVector> VerticesQ;
	// Counterclockwise viewed from air. The first CoreIndexCount indices are
	// owned by this tile; the remainder provide rasterization border geometry.
	TArray<uint32> Indices;
	int32 CoreIndexCount = 0;
	uint64 GeometryHash = 0;

	[[nodiscard]] FVector3d GetLocalVertexCm(int32 Index) const
	{
		return FVector3d(VerticesQ[Index])
			 * (Layout.BaseVoxelSizeCm / FVoxelLandNavigationTileLayout::QuantizationUnitsPerCell);
	}
};
