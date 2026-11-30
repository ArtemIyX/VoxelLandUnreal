#pragma once

#include "CoreMinimal.h"

struct FVoxelLandNavigationTileGeometry;
struct FVoxelLandNavigationTileLayout;
struct FVoxelLandRecastProfile;
class FVoxelLandRecastTileProduct;

class VOXELLANDRECAST_API FVoxelLandRecastSurface final
{
public:
	FVoxelLandRecastSurface();
	~FVoxelLandRecastSurface();

	FVoxelLandRecastSurface(const FVoxelLandRecastSurface&) = delete;
	FVoxelLandRecastSurface& operator=(const FVoxelLandRecastSurface&) = delete;

	// Build a tile from immutable geometry on any thread. Publish and query on the owning thread.
	[[nodiscard]] static bool BuildTile(const FVoxelLandNavigationTileGeometry& Geometry,
		const FVoxelLandRecastProfile& Profile, FVoxelLandRecastTileProduct& Out);
	[[nodiscard]] bool Initialize(
		const FVoxelLandRecastProfile& Profile, const FVoxelLandNavigationTileLayout& Layout, int32 MaxTiles);
	[[nodiscard]] bool InstallTile(const FVoxelLandRecastTileProduct& Tile);
	void RemoveTile(FIntPoint Tile);

	[[nodiscard]] bool FindPath(
		const FVector3d& Start, const FVector3d& Goal, const FVector3d& Projection, TArray<FVector3d>& OutPath) const;
	[[nodiscard]] int64 GetResidentTileBytes() const;

private:
	[[nodiscard]] bool InstallRawTile(FIntPoint Tile, TConstArrayView<uint8> TileData);

	class FBackend;
	TUniquePtr<FBackend> Backend;
};
