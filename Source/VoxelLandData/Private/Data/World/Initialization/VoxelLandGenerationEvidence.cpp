#include "Data/World/Initialization/VoxelLandGenerationEvidence.h"

bool FVoxelLandGenerationEvidence::HasPrepass() const
{
	return Version != 0 && TerrainSource == EVoxelLandTerrainSource::HeightTerrain
		&& WorldExtent == EVoxelLandWorldExtent::Finite;
}

bool FVoxelLandGenerationEvidence::IsWellFormed() const
{
	if (Version == 0)
	{
		return *this == FVoxelLandGenerationEvidence{};
	}
	return Version == CurrentVersion
		&& (TerrainSource == EVoxelLandTerrainSource::HeightTerrain
			|| TerrainSource == EVoxelLandTerrainSource::DirectDensity)
		&& (WorldExtent == EVoxelLandWorldExtent::Finite || WorldExtent == EVoxelLandWorldExtent::Infinite)
		&& (HasPrepass() || PrepassHash == 0);
}

bool FVoxelLandGenerationEvidence::operator==(const FVoxelLandGenerationEvidence& Other) const
{
	return Version == Other.Version && TerrainSource == Other.TerrainSource && WorldExtent == Other.WorldExtent
		&& ProgramFingerprint == Other.ProgramFingerprint && RecipeFingerprint == Other.RecipeFingerprint
		&& GenerationFingerprint == Other.GenerationFingerprint && PrepassHash == Other.PrepassHash;
}
