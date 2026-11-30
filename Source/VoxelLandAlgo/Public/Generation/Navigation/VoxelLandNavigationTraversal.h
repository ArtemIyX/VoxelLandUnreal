#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationTileStatus.h"

struct FVoxelLandNavigationTileGeometry;
struct FVoxelLandNavigationTraversalCandidate;
struct FVoxelLandNavigationTraversalSettings;

class VOXELLANDALGO_API FVoxelLandNavigationTraversal final
{
public:
	// Paired directional candidates for a surface discontinuity. On failure Out is untouched.
	[[nodiscard]] static EVoxelLandNavigationTileStatus Collect(const FVoxelLandNavigationTileGeometry& Geometry,
		const FVoxelLandNavigationTraversalSettings& Settings, TArray<FVoxelLandNavigationTraversalCandidate>& Out,
		TFunctionRef<bool()> IsCancelled);
};
