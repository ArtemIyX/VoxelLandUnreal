#pragma once

#include "CoreMinimal.h"

struct FVoxelLandNavigationCoarseEdge;
struct FVoxelLandNavigationCoarseNode;
struct FVoxelLandNavigationTileGeometry;
struct FVoxelLandNavigationRoute;
struct FVoxelLandNavigationRouteRequest;

class VOXELLANDALGO_API FVoxelLandNavigationCoarseRouter final
{
public:
	[[nodiscard]] static FVoxelLandNavigationCoarseNode SampleTile(const FVoxelLandNavigationTileGeometry& Geometry);

	// Missing window entries are pending. Known empty cells have bHasSurface=false.
	// A cost callback returns unset to exclude an edge. It executes on the caller's thread.
	[[nodiscard]] static FVoxelLandNavigationRoute Route(const FVoxelLandNavigationRouteRequest& Request,
		const TMap<FIntPoint, FVoxelLandNavigationCoarseNode>& Nodes,
		TFunctionRef<TOptional<double>(const FVoxelLandNavigationCoarseEdge&)> GetCost);
	[[nodiscard]] static FVoxelLandNavigationRoute Route(
		const FVoxelLandNavigationRouteRequest& Request, const TMap<FIntPoint, FVoxelLandNavigationCoarseNode>& Nodes);

private:
	[[nodiscard]] static TOptional<double> GetBaseCost(const FVoxelLandNavigationCoarseEdge& Edge);
};
