#include "VoxelLandNavigationRuntime.h"

FVoxelLandNavigationDemandStats FVoxelLandNavigationRuntime::GetStats() const
{
	using EStatus = EVoxelLandNavigationTileStatus;
	FVoxelLandNavigationDemandStats Stats = Totals;
	Stats.Consumers = Consumers.Num();
	Stats.RetainedGeometryBytes = GeometryBytes;
	TSet<FVoxelLandChunkKey> Unique;
	for (const TPair<uint64, FVoxelLandNavigationTileRecord>& Entry : Tiles)
	{
		const FVoxelLandNavigationTileRecord& Tile = Entry.Value;
		Stats.ActiveJobs += Tile.Job.IsValid();
		Stats.PinnedLeases += Tile.Lease.IsValid();
		if (Tile.Lease.IsValid())
		{
			for (const FVoxelLandChunkKey& Key : Tile.SourceKeys)
			{
				Unique.Add(Key);
			}
		}
		if (Tile.OwnerCount != 0)
		{
			++Stats.RequestedTiles;
			Stats.PendingTiles += Tile.Result.Status == EStatus::Pending && !Tile.Job.IsValid();
			Stats.ReadyTiles += Tile.Result.Status == EStatus::Ready || Tile.Result.Status == EStatus::ReadyEmpty;
		}
	}
	Stats.UniqueSourceChunks = Unique.Num();
	return Stats;
}
