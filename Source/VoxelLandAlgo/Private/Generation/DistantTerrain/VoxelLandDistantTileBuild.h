#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileGeometry.h"
#include "Data/Field/Chunks/VoxelLandError.h"

class FVoxelLandGenerator;
class FVoxelLandM4HeightGrid;

class FVoxelLandDistantTileBuild final
{
public:
	explicit FVoxelLandDistantTileBuild(const FVoxelLandM4HeightGrid& Grid);
	explicit FVoxelLandDistantTileBuild(const FVoxelLandGenerator& Generator);

	[[nodiscard]] FVoxelLandError Run(const FVoxelLandDistantTileRequest& Request,
		FVoxelLandDistantTileGeometry::FPtr& Out, TFunctionRef<bool()> IsCancelled) const;

	[[nodiscard]] static bool TryGetSpacing(int32 BaseSpacingCm, uint8 Lod, int64& Out);
	[[nodiscard]] static bool TryGetOrigin(const FVoxelLandDistantTileKey& Key, int64 Spacing, FInt64Point& Out);
	[[nodiscard]] static int64 FloorDivide(int64 Value, int64 Divisor);

private:
	static constexpr int32 PollInterval = 64;
	static constexpr int32 ProbesPerNormal = 4;
	static constexpr int64 LogicalLimit = FVoxelLandDistantTileRequest::MaxLogicalCoordinateCm;

	[[nodiscard]] FVoxelLandError BuildLayout(FVoxelLandDistantTileGeometry& Tile) const;
	[[nodiscard]] FVoxelLandError Sample(
		TConstArrayView<FInt64Vector> Locations, TArray<int32>& Heights, TFunctionRef<bool()> IsCancelled) const;
	[[nodiscard]] FVoxelLandError StoreSamples(FVoxelLandDistantTileGeometry& Tile,
		TConstArrayView<FInt64Vector> Locations, TConstArrayView<int32> Heights,
		TFunctionRef<bool()> IsCancelled) const;

	static void FillAxis(
		TArray<int64>& Out, int64 CoreMin, int64 CoreMax, int64 DomainMin, int64 DomainMax, int64 Spacing);
	static void AddRim(FVoxelLandDistantTileGeometry& Tile, EVoxelLandDistantTileEdge Edge);
	void QueueSamples(const FVoxelLandDistantTileGeometry& Tile, TArray<FInt64Vector>& Locations) const;
	void AddNormalProbes(const FInt64Vector& Point, int64 Step, TArray<FInt64Vector>& Locations) const;
	[[nodiscard]] static FVector3f ReadNormal(
		int32 Probe, TConstArrayView<FInt64Vector> Locations, TConstArrayView<int32> Heights);
	[[nodiscard]] static FVoxelLandError Cancelled();

	const FVoxelLandM4HeightGrid* FiniteGrid = nullptr;
	const FVoxelLandGenerator* InfiniteGenerator = nullptr;
	FInt64Point DomainMin = FInt64Point(-LogicalLimit, -LogicalLimit);
	FInt64Point DomainMax = FInt64Point(LogicalLimit, LogicalLimit);
	FVoxelLandDistantHeightEncoding Encoding{
		-FVoxelLandDistantHeightEncoding::MaxSourceHeightQ8, FVoxelLandDistantHeightEncoding::MaxSourceHeightQ8};
};
