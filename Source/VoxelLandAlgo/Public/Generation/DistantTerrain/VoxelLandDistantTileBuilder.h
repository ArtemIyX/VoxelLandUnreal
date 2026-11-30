#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileAppearance.h"
#include "Data/Field/Chunks/VoxelLandError.h"

class FVoxelLandGenerator;
class FVoxelLandM4HeightGrid;
struct FVoxelLandMaterialAppearance;

class VOXELLANDALGO_API FVoxelLandDistantTileBuilder final
{
public:
	[[nodiscard]] static bool TryMakeKey(
		const FInt64Point& LogicalPointCm, int32 BaseSpacingCm, uint8 Lod, FVoxelLandDistantTileKey& OutKey);

	// A disjoint or zero-area finite tile reports InvalidContext. Failures leave the previous output untouched.
	[[nodiscard]] static FVoxelLandError BuildFinite(const FVoxelLandDistantTileRequest& Request,
		const FVoxelLandM4HeightGrid& Grid, FVoxelLandDistantTileGeometry::FPtr& Out, TFunctionRef<bool()> IsCancelled);
	// The existing authored height clipmap sampler requires a worker thread.
	[[nodiscard]] static FVoxelLandError BuildInfinite(const FVoxelLandDistantTileRequest& Request,
		const FVoxelLandGenerator& Generator, FVoxelLandDistantTileGeometry::FPtr& Out,
		TFunctionRef<bool()> IsCancelled);

	[[nodiscard]] static FVoxelLandError BuildAppearance(const FVoxelLandDistantTileGeometry::FPtr& Geometry,
		const FVoxelLandMaterialAppearance& Appearance, uint64 AppearanceRevision,
		FVoxelLandDistantTileAppearance::FPtr& Out, TFunctionRef<bool()> IsCancelled);
};
