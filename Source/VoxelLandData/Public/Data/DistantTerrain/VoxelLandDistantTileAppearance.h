#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileGeometry.h"
#include "Data/Meshing/VoxelLandMaterialBlend.h"

struct FVoxelLandDistantTileAppearance
{
	using FPtr = TSharedPtr<const FVoxelLandDistantTileAppearance, ESPMode::ThreadSafe>;

	FVoxelLandDistantTileGeometry::FPtr Geometry;
	uint64 AppearanceRevision = 0;
	TArray<FLinearColor> MacroColors;
	// Same ordering as Geometry's page and rim. Up to two nonzero slots per sample.
	TArray<FVoxelLandMaterialBlend> Page;
	TArray<FVoxelLandMaterialBlend> Rim;
};
