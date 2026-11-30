#include "Generation/DistantTerrain/VoxelLandDistantTileBuilder.h"
#include "Generation/DistantTerrain/VoxelLandDistantTileBuild.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"

bool FVoxelLandDistantTileBuilder::TryMakeKey(
	const FInt64Point& LogicalPointCm, const int32 BaseSpacingCm, const uint8 Lod, FVoxelLandDistantTileKey& OutKey)
{
	int64 Spacing = 0;
	if (!FVoxelLandDistantTileBuild::TryGetSpacing(BaseSpacingCm, Lod, Spacing))
	{
		return false;
	}

	const int64 Span = Spacing * FVoxelLandDistantTileRequest::CellsPerAxis;
	const FVoxelLandDistantTileKey Candidate{
		FInt64Point(FVoxelLandDistantTileBuild::FloorDivide(LogicalPointCm.X, Span),
			FVoxelLandDistantTileBuild::FloorDivide(LogicalPointCm.Y, Span)),
		Lod};
	FInt64Point Origin;
	if (!FVoxelLandDistantTileBuild::TryGetOrigin(Candidate, Spacing, Origin))
	{
		return false;
	}
	OutKey = Candidate;
	return true;
}

FVoxelLandError FVoxelLandDistantTileBuilder::BuildFinite(const FVoxelLandDistantTileRequest& Request,
	const FVoxelLandM4HeightGrid& Grid, FVoxelLandDistantTileGeometry::FPtr& Out, TFunctionRef<bool()> IsCancelled)
{
	return FVoxelLandDistantTileBuild(Grid).Run(Request, Out, IsCancelled);
}

FVoxelLandError FVoxelLandDistantTileBuilder::BuildInfinite(const FVoxelLandDistantTileRequest& Request,
	const FVoxelLandGenerator& Generator, FVoxelLandDistantTileGeometry::FPtr& Out, TFunctionRef<bool()> IsCancelled)
{
	if (!Generator.SupportsHeightClipmap())
	{
		return {
			EVoxelLandErrorCode::UnsupportedLod, TEXT("Distant terrain requires a supported authored Height source.")};
	}
	return FVoxelLandDistantTileBuild(Generator).Run(Request, Out, IsCancelled);
}
