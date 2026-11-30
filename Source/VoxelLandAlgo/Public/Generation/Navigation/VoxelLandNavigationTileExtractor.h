#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationTileResult.h"

class FVoxelLandCollisionField;
struct FVoxelLandNavigationTileGeometry;
struct FVoxelLandNavigationTileLayout;
struct FVoxelLandNavigationTileRequest;

class VOXELLANDALGO_API FVoxelLandNavigationTileExtractor final
{
public:
	static constexpr int32 MaxTileSizeCells = 128;
	static constexpr int32 MaxBorderCells = 64;
	static constexpr int32 MaxLatticeSamples = 1024 * 1024;
	static constexpr int32 MaxOutputIndices = 1024 * 1024;
	static constexpr int32 MaxSourceChunks = 512;

	// Geometry and key outputs remain untouched when the operation fails.
	[[nodiscard]] static FVoxelLandNavigationTileResult Resolve(const FVoxelLandNavigationTileRequest& Request,
		double BaseVoxelSizeCm, FVoxelLandNavigationTileLayout& OutLayout);
	[[nodiscard]] static FVoxelLandNavigationTileResult CollectSourceKeys(const FVoxelLandCollisionField& Field,
		const FVoxelLandNavigationTileLayout& Layout, TArray<FVoxelLandChunkKey>& Out);
	[[nodiscard]] static FVoxelLandNavigationTileResult Extract(const FVoxelLandCollisionField& Field,
		const FVoxelLandNavigationTileLayout& Layout, FVoxelLandNavigationTileGeometry& Out,
		TFunctionRef<bool()> IsCancelled);

private:
	static FVoxelLandNavigationTileResult CollectResolvedSourceKeys(const FVoxelLandCollisionField& Field,
		const FVoxelLandNavigationTileLayout& Layout, TArray<FVoxelLandChunkKey>& Out);
	static uint64 HashLayout(const FVoxelLandNavigationTileLayout& Layout);
	static TOptional<uint64> HashGeometry(
		const FVoxelLandNavigationTileGeometry& Geometry, TFunctionRef<bool()> IsCancelled);
	static FVoxelLandNavigationTileResult ValidateLayout(const FVoxelLandCollisionField& Field,
		const FVoxelLandNavigationTileLayout& Layout, FVoxelLandNavigationTileLayout& Out);
};
