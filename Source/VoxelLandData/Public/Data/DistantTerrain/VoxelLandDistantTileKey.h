#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantTileKey
{
	FInt64Point Coordinate = FInt64Point::ZeroValue;
	uint8 Lod = 0;

	bool operator==(const FVoxelLandDistantTileKey&) const = default;

	friend uint32 GetTypeHash(const FVoxelLandDistantTileKey& Key)
	{
		return HashCombineFast(GetTypeHash(Key.Coordinate), GetTypeHash(Key.Lod));
	}
};
