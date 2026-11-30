#pragma once

#include "CoreMinimal.h"

struct FVoxelLandMeshData;

struct FVoxelLandDistantCoverageDraw
{
	FVector2D LogicalOriginCm = FVector2D::ZeroVector;
	TSharedPtr<const FVoxelLandMeshData, ESPMode::ThreadSafe> Terrain;
};
