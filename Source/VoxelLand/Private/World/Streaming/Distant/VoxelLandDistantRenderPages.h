#pragma once

#include "CoreMinimal.h"
#include "PixelFormat.h"

#include "Rendering/Distant/VoxelLandDistantTileRenderData.h"

struct FVoxelLandDistantTileAppearance;
struct FVoxelLandDistantTileGeometry;

class FVoxelLandDistantRenderPages final
{
public:
	static constexpr double BackingInsetCm = 50.0;

	[[nodiscard]] static int64 EstimateBytes(const FVoxelLandDistantTileGeometry& Geometry, bool bHasAppearance);
	[[nodiscard]] static bool Build(const FVoxelLandDistantTileGeometry& Geometry,
		const FVoxelLandDistantTileAppearance* Appearance, double OriginZ, FVoxelLandDistantTileRenderData& Out);

private:
	static UTexture2D* Upload(FIntPoint Size, EPixelFormat Format, TConstArrayView<uint8> Bytes);
	static bool BuildStitches(const FVoxelLandDistantTileGeometry& Geometry, FVoxelLandDistantTileRenderData& Out);
	static void BuildMacro(const FVoxelLandDistantTileAppearance& Appearance, FVoxelLandDistantTileRenderData& Out);
};
