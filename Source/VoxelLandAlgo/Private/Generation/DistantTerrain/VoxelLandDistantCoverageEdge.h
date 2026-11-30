#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantCoverageEdge
{
	FVector2D First;
	FVector2D Last;

	bool operator==(const FVoxelLandDistantCoverageEdge&) const = default;

	friend uint32 GetTypeHash(const FVoxelLandDistantCoverageEdge& Edge)
	{
		return HashCombineFast(GetTypeHash(Edge.First), GetTypeHash(Edge.Last));
	}
};
