#include "World/VoxelLandWorld.h"

#include "Data/World/Streaming/VoxelLandFieldStreamingStats.h"
#include "Data/World/Streaming/VoxelLandWorldState.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"

bool AVoxelLandWorld::GetFieldStreamingStats(FVoxelLandFieldStreamingStats& Out) const
{
	check(IsInGameThread());
	if (!State)
	{
		return false;
	}
	FVoxelLandFieldStreamingStats Stats;
	Stats.CollisionLeases = State->CollisionLeases.Num();
	Stats.InFlightDensityPayloadUpperBoundBytes = int64(State->Active) * FVoxelLandChunkData::DensityPayloadBytes;
	Stats.ChunkSizeCm = FVoxelLandChunkData::Cells * State->Generator->GetProfile().VoxelSizeCm;
	Stats.LocalRenderCenter = State->LocalRenderCenter;
	Stats.bHasLocalRenderCenter = State->bHasLocalRenderCenter;
	Stats.bDataOnly = State->bServer;
	Stats.PublishedClipmapLeaves = M7PublishedLeafCount;
	if (const TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe> Grid = State->Generator->GetM4HeightGrid())
	{
		Stats.FinitePrepassBytes = Grid->GetSampleAllocatedBytes();
	}
	Stats.FinitePrepassReservedBytes = GetFinitePrepassReservedBytes();
	for (const TPair<FVoxelLandChunkKey, VoxelLandWorldPrivate::FRecord>& Entry : State->Records)
	{
		const VoxelLandWorldPrivate::FRecord& Record = Entry.Value;
		Stats.UniqueLeasedChunks += Record.CollisionOwners != 0;
		Stats.QueuedChunks += Record.bQueued;
		Stats.ActiveChunks += Record.bRunning;
		Stats.RenderDemandedChunks += Record.bDemand;
		if (Record.Data)
		{
			++Stats.ReadyChunks;
			Stats.ResidentDensityBytes += static_cast<int64>(Record.Data->Density.GetAllocatedSize());
		}
	}
	Out = Stats;
	return true;
}
