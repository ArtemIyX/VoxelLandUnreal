#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileAppearance.h"
#include "Data/Field/Chunks/VoxelLandError.h"

class FVoxelLandGenerator;
class FVoxelLandM4HeightGrid;
struct FVoxelLandMaterialAppearance;

class FVoxelLandDistantStreamJob final
{
public:
	void Run();

	FVoxelLandDistantTileRequest Request;
	TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe> Generator;
	TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe> FiniteGrid;
	TSharedPtr<const FVoxelLandMaterialAppearance, ESPMode::ThreadSafe> AppearanceSource;
	uint64 AppearanceRevision = 0;
	TAtomic<bool> bCancelled{false};

	// Observed only after the associated future completes.
	FVoxelLandDistantTileGeometry::FPtr Geometry;
	FVoxelLandDistantTileAppearance::FPtr Appearance;
	FVoxelLandError GeometryError;
	FVoxelLandError AppearanceError;
};
