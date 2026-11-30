#pragma once

#include "CoreMinimal.h"

struct FVoxelLandRecastTileSource
{
	FIntPoint Tile = FIntPoint::ZeroValue;
	FBox3d Core = FBox3d(ForceInit);
	FBox3d Padded = FBox3d(ForceInit);
	TConstArrayView<FVector3d> Vertices;
	TConstArrayView<int32> Indices;
};
