#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileEdge.h"
#include "Data/DistantTerrain/VoxelLandDistantTileKey.h"

struct FVoxelLandDistantTileRequest
{
	static constexpr int32 CellsPerAxis = 32;
	static constexpr uint8 MaxLod = 8;
	static constexpr int32 MaxSpacingCm = 1 << 18;
	static constexpr int64 MaxLogicalCoordinateCm = int64{1} << 50;

	FVoxelLandDistantTileKey Key;
	int32 BaseSpacingCm = 400;
	// Match the foreground base voxel spacing. Freeze this value across all rings of a source.
	int32 NormalStepCm = 100;
	uint64 SourceRevision = 0;
	EVoxelLandDistantTileEdge FinerEdges = EVoxelLandDistantTileEdge::None;

	bool operator==(const FVoxelLandDistantTileRequest&) const = default;

	friend uint32 GetTypeHash(const FVoxelLandDistantTileRequest& Request)
	{
		const uint32 Lattice = HashCombineFast(GetTypeHash(Request.Key), GetTypeHash(Request.BaseSpacingCm));
		const uint32 Source = HashCombineFast(GetTypeHash(Request.SourceRevision), GetTypeHash(Request.NormalStepCm));
		return HashCombineFast(HashCombineFast(Lattice, Source), GetTypeHash(static_cast<uint8>(Request.FinerEdges)));
	}
};
