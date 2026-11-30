#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationTileLayout.h"
#include "VoxelLandRecastProfile.h"

class FVoxelLandRecastSurface;

class FVoxelLandRecastTileProduct final
{
public:
	[[nodiscard]] bool IsReady() const { return bIsReady; }
	[[nodiscard]] int64 GetTileBytes() const { return Bytes.Num(); }

private:
	friend class FVoxelLandRecastSurface;

	FVoxelLandNavigationTileLayout Layout;
	FVoxelLandRecastProfile Profile;
	TArray<uint8> Bytes;
	bool bIsReady = false;
};
