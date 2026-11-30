#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationLatticeBounds.h"

struct FVoxelLandNavigationTileRequest
{
	// Dimensions and origins are in the completed LOD 0 lattice.
	FInt64Point GridOrigin = FInt64Point::ZeroValue;
	FIntPoint Tile = FIntPoint::ZeroValue;
	int32 TileSizeCells = 32;
	int64 MinZ = -16;
	int64 MaxZ = 16;
	int32 BorderCells = 4;
	uint8 SampleLOD = 0;
	uint32 GridRevision = 1;
	uint64 GenerationFingerprint = 0;
	// Scheduling hint. Tile geometry identity excludes priority.
	int32 Priority = 0;
	// Optional resolved zone boundary, exclusive at Max for face ownership.
	TOptional<FVoxelLandNavigationLatticeBounds> Domain;
};
