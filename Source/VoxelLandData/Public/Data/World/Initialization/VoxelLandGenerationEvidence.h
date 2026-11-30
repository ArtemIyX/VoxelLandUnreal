#pragma once

#include "CoreMinimal.h"
#include "Data/World/Configuration/VoxelLandTerrainSource.h"
#include "Data/World/Configuration/VoxelLandWorldExtent.h"
#include "VoxelLandGenerationEvidence.generated.h"

USTRUCT()
struct VOXELLANDDATA_API FVoxelLandGenerationEvidence
{
	GENERATED_BODY()

	static constexpr uint32 CurrentVersion = 1;

	UPROPERTY()
	uint32 Version = 0;

	UPROPERTY()
	EVoxelLandTerrainSource TerrainSource = EVoxelLandTerrainSource::HeightTerrain;

	UPROPERTY()
	EVoxelLandWorldExtent WorldExtent = EVoxelLandWorldExtent::Finite;

	UPROPERTY()
	uint64 ProgramFingerprint = 0;

	UPROPERTY()
	uint64 RecipeFingerprint = 0;

	UPROPERTY()
	uint64 GenerationFingerprint = 0;

	// Finite Height has a prepass. Its result remains present even without erosion.
	UPROPERTY()
	uint64 PrepassHash = 0;

	bool HasPrepass() const;
	[[nodiscard]] bool IsWellFormed() const;
	bool operator==(const FVoxelLandGenerationEvidence& Other) const;
};
