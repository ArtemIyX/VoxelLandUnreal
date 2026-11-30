#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationDemandStats.h"
#include "VoxelLandNavigationTileRecord.h"

class AVoxelLandWorld;

class FVoxelLandNavigationRuntime final
{
public:
	static constexpr int32 MaxConsumers = 4;
	static constexpr int32 MaxTilesPerConsumer = 8;
	static constexpr int32 MaxTiles = 32;
	static constexpr int32 MaxPinnedTiles = 8;
	static constexpr int64 MaxGeometryBytes = 64ll * 1024 * 1024;

	FVoxelLandNavigationTileResult Update(AVoxelLandWorld& World, const FGuid& ConsumerId,
		TConstArrayView<FVoxelLandNavigationTileRequest> Requests, TArray<uint64>& OutContentKeys);
	void Release(AVoxelLandWorld& World, const FGuid& ConsumerId);
	FVoxelLandNavigationTileResult GetTile(
		uint64 ContentKey, TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe>& Out) const;
	FVoxelLandNavigationDemandStats GetStats() const;
	void Advance(AVoxelLandWorld& World);
	void Shutdown(AVoxelLandWorld& World);

private:
	using FTileMap = TMap<uint64, FVoxelLandNavigationTileRecord>;
	using FContentPriorities = TMap<uint64, int32>;

	FVoxelLandNavigationTileResult StageRequests(AVoxelLandWorld& World,
		TConstArrayView<FVoxelLandNavigationTileRequest> Requests, FContentPriorities& Desired, FTileMap& Staged,
		TArray<uint64>& OutKeys);
	bool StageLeases(AVoxelLandWorld& World, FTileMap& Staged);
	void RecountOwners(AVoxelLandWorld& World);
	void ReleaseLease(AVoxelLandWorld& World, FVoxelLandNavigationTileRecord& Tile);
	void PublishCompletions(AVoxelLandWorld& World);
	void StartWorkers(AVoxelLandWorld& World);
	void Complete(AVoxelLandWorld& World, FVoxelLandNavigationTileRecord& Tile, FVoxelLandNavigationJobResult&& Done);
	static FVoxelLandNavigationTileResult ResolveRequest(const AVoxelLandWorld& World,
		const FVoxelLandNavigationTileRequest& Request, FVoxelLandNavigationTileLayout& Out);
	static bool HasSameContent(const FVoxelLandNavigationTileLayout& A, const FVoxelLandNavigationTileLayout& B);
	FVoxelLandNavigationTileResult Refuse(const TCHAR* Error);

	FTileMap Tiles;
	TMap<FGuid, FContentPriorities> Consumers;
	FVoxelLandNavigationDemandStats Totals;
	uint64 TickIndex = 0;
	int64 GeometryBytes = 0;
};
