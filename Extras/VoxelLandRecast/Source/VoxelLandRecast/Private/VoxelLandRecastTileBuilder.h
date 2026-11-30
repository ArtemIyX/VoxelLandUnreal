#pragma once

#include "CoreMinimal.h"

struct FVoxelLandRecastProfile;
struct FVoxelLandRecastTileSource;

class FVoxelLandRecastTileBuilder final
{
public:
	[[nodiscard]] static bool Build(
		const FVoxelLandRecastTileSource& Source, const FVoxelLandRecastProfile& Profile, TArray<uint8>& OutBytes);
};
