#pragma once

#include "CoreMinimal.h"

class UTexture2D;
struct FVoxelLandDistantCoveragePage;
struct FVoxelLandDistantCoverageRasterFrame;

class FVoxelLandDistantCoverageTexture final
{
public:
	// 440 x 441 BGRA8 fits the 768 KiB mask share of a 1 MiB combined upload cap.
	static constexpr int32 Axis = 440;

	[[nodiscard]] static UTexture2D* Create();
	static void Invalidate(UTexture2D& Texture);
	[[nodiscard]] static bool Upload(UTexture2D& Texture, const FVoxelLandDistantCoverageRasterFrame& Frame,
		const FVoxelLandDistantCoveragePage& Page, const FIntVector& WorldOrigin, FVector2D LogicalHeightRangeCm);
};
