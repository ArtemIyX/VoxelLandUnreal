#include "VoxelLandNavigationRuntime.h"

#include "Data/World/Streaming/VoxelLandWorldState.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"
#include "VoxelLandNavigationCancellation.h"
#include "World/VoxelLandWorld.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FVoxelLandNavigationTileResult FVoxelLandNavigationRuntime::Update(AVoxelLandWorld& World, const FGuid& ConsumerId,
	TConstArrayView<FVoxelLandNavigationTileRequest> Requests, TArray<uint64>& OutContentKeys)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_UpdateNavigationDemand);
	const FContentPriorities* Previous = Consumers.Find(ConsumerId);
	if (Requests.Num() > MaxTilesPerConsumer || (!Previous && Consumers.Num() >= MaxConsumers))
	{
		return Refuse(TEXT("Navigation demand exceeds the consumer or tile limit."));
	}

	FContentPriorities Desired;
	FTileMap Staged;
	TArray<uint64> Keys;
	Keys.Reserve(Requests.Num());
	const FVoxelLandNavigationTileResult Prepared = StageRequests(World, Requests, Desired, Staged, Keys);
	if (Prepared.Status != EStatus::Ready)
	{
		Totals.BudgetRefusals += Prepared.Status == EStatus::BudgetRefused;
		return Prepared;
	}

	int32 RetainedTiles = Tiles.Num() + Staged.Num();
	int32 PinnedTiles = Staged.Num();
	for (const TPair<uint64, FVoxelLandNavigationTileRecord>& Entry : Tiles)
	{
		const bool bDropsLastOwner = Previous && Previous->Contains(Entry.Key) && Entry.Value.OwnerCount == 1
								  && !Desired.Contains(Entry.Key) && !Entry.Value.Job.IsValid();
		RetainedTiles -= bDropsLastOwner;
		PinnedTiles += Entry.Value.Lease.IsValid();
	}
	if (RetainedTiles > MaxTiles || PinnedTiles > MaxPinnedTiles)
	{
		return Refuse(TEXT("Navigation demand exceeds the shared tile or outstanding source budget."));
	}
	if (!StageLeases(World, Staged))
	{
		return Refuse(TEXT("The terrain budget refused the new navigation leases without eviction."));
	}

	for (TPair<uint64, FVoxelLandNavigationTileRecord>& Entry : Staged)
	{
		Tiles.Add(Entry.Key, MoveTemp(Entry.Value));
	}
	Consumers.Add(ConsumerId, MoveTemp(Desired));
	RecountOwners(World);
	bool bHasPending = false;
	for (uint64 Key : Keys)
	{
		bHasPending |= Tiles.FindChecked(Key).Result.Status == EStatus::Pending;
	}
	OutContentKeys = MoveTemp(Keys);
	return {bHasPending ? EStatus::Pending : EStatus::Ready, {}, {}};
}

FVoxelLandNavigationTileResult FVoxelLandNavigationRuntime::StageRequests(AVoxelLandWorld& World,
	TConstArrayView<FVoxelLandNavigationTileRequest> Requests, FContentPriorities& Desired, FTileMap& Staged,
	TArray<uint64>& OutKeys)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	const FVoxelLandGenerator& Generator = *World.State->Generator;
	const FVoxelLandCollisionField Coordinates(
		Generator.GetProfile().VoxelSizeCm, {}, Generator.GetDirectDensityBounds());
	for (const FVoxelLandNavigationTileRequest& Request : Requests)
	{
		FVoxelLandNavigationTileLayout Layout;
		const FVoxelLandNavigationTileResult Resolved = ResolveRequest(World, Request, Layout);
		if (Resolved.Status != EStatus::Ready)
		{
			return Resolved;
		}
		const uint64 Key = Layout.ContentKey;
		const FVoxelLandNavigationTileRecord* Existing = Tiles.Find(Key);
		if (!Existing)
		{
			Existing = Staged.Find(Key);
		}
		if (Existing && !HasSameContent(Existing->Layout, Layout))
		{
			return {EStatus::Failed, TEXT("Different navigation requests produced the same content key."), {}};
		}
		if (Existing && Existing->Result.Status != EStatus::Pending && Existing->Result.Status != EStatus::Ready
			&& Existing->Result.Status != EStatus::ReadyEmpty)
		{
			return Existing->Result;
		}
		if (!Existing)
		{
			FVoxelLandNavigationTileRecord Candidate;
			const FVoxelLandNavigationTileResult Sources =
				FVoxelLandNavigationTileExtractor::CollectSourceKeys(Coordinates, Layout, Candidate.SourceKeys);
			if (Sources.Status != EStatus::Ready)
			{
				return Sources;
			}
			if (Candidate.SourceKeys.Num() > AVoxelLandWorld::MaxCollisionKeysPerConsumer)
			{
				return {EStatus::BudgetRefused, TEXT("Navigation tile exceeds the maximum source keys per lease."), {}};
			}
			for (const FVoxelLandChunkKey& Chunk : Candidate.SourceKeys)
			{
				if (!World.CanRequestChunk(Chunk))
				{
					return {EStatus::OutsideDomain,
						TEXT("The resolved navigation footprint needs a chunk outside the accepted terrain domain."),
						{}};
				}
			}
			Candidate.Layout = MoveTemp(Layout);
			Candidate.QueuedAtTick = TickIndex;
			Staged.Add(Key, MoveTemp(Candidate));
		}
		if (int32* Priority = Desired.Find(Key))
		{
			*Priority = FMath::Max(*Priority, Request.Priority);
		}
		else
		{
			Desired.Add(Key, Request.Priority);
		}
		OutKeys.Add(Key);
	}
	return {EStatus::Ready, {}, {}};
}

bool FVoxelLandNavigationRuntime::StageLeases(AVoxelLandWorld& World, FTileMap& Staged)
{
	TSet<FVoxelLandChunkKey> NewRecords;
	const bool bWasDemandComplete = World.State->bDemandComplete;
	for (TPair<uint64, FVoxelLandNavigationTileRecord>& Entry : Staged)
	{
		for (const FVoxelLandChunkKey& Source : Entry.Value.SourceKeys)
		{
			if (!World.State->Records.Contains(Source))
			{
				NewRecords.Add(Source);
			}
		}
		const FGuid Lease = FGuid::NewGuid();
		if (!World.State->CollisionLeases.Contains(Lease)
			&& World.UpdateCollisionDemandInternal(Lease, Entry.Value.SourceKeys, false))
		{
			Entry.Value.Lease = Lease;
			continue;
		}

		// No eviction or terrain dispatch occurs inside this game-thread stage.
		for (TPair<uint64, FVoxelLandNavigationTileRecord>& Rollback : Staged)
		{
			ReleaseLease(World, Rollback.Value);
		}
		for (const FVoxelLandChunkKey& Key : NewRecords)
		{
			const VoxelLandWorldPrivate::FRecord* Record = World.State->Records.Find(Key);
			if (Record && !Record->HasDemand() && !Record->bRunning && !Record->Data)
			{
				World.State->Records.Remove(Key);
			}
		}
		World.State->bDemandComplete = bWasDemandComplete;
		return false;
	}
	return true;
}

void FVoxelLandNavigationRuntime::RecountOwners(AVoxelLandWorld& World)
{
	for (TPair<uint64, FVoxelLandNavigationTileRecord>& Entry : Tiles)
	{
		Entry.Value.OwnerCount = 0;
		Entry.Value.Priority = MIN_int32;
	}
	for (const TPair<FGuid, FContentPriorities>& Consumer : Consumers)
	{
		for (const TPair<uint64, int32>& Entry : Consumer.Value)
		{
			FVoxelLandNavigationTileRecord& Tile = Tiles.FindChecked(Entry.Key);
			++Tile.OwnerCount;
			Tile.Priority = FMath::Max(Tile.Priority, Entry.Value);
		}
	}
	for (FTileMap::TIterator It = Tiles.CreateIterator(); It; ++It)
	{
		FVoxelLandNavigationTileRecord& Tile = It.Value();
		if (Tile.OwnerCount != 0)
		{
			continue;
		}
		if (Tile.Job.IsValid())
		{
			Tile.Cancellation->Cancel();
			continue;
		}
		ReleaseLease(World, Tile);
		GeometryBytes -= Tile.GeometryBytes;
		It.RemoveCurrent();
	}
}

void FVoxelLandNavigationRuntime::Release(AVoxelLandWorld& World, const FGuid& ConsumerId)
{
	if (Consumers.Remove(ConsumerId) != 0)
	{
		RecountOwners(World);
	}
}

void FVoxelLandNavigationRuntime::ReleaseLease(AVoxelLandWorld& World, FVoxelLandNavigationTileRecord& Tile)
{
	if (Tile.Lease.IsValid())
	{
		World.ReleaseCollisionDemand(Tile.Lease);
		Tile.Lease.Invalidate();
	}
	Tile.SourceKeys.Reset();
}

FVoxelLandNavigationTileResult FVoxelLandNavigationRuntime::GetTile(
	uint64 ContentKey, TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe>& Out) const
{
	const FVoxelLandNavigationTileRecord* Tile = Tiles.Find(ContentKey);
	if (!Tile || Tile->OwnerCount == 0)
	{
		return {EVoxelLandNavigationTileStatus::Stale, {}, {}};
	}
	if (Tile->Geometry)
	{
		Out = Tile->Geometry;
	}
	return Tile->Result;
}

FVoxelLandNavigationTileResult FVoxelLandNavigationRuntime::Refuse(const TCHAR* Error)
{
	++Totals.BudgetRefusals;
	return {EVoxelLandNavigationTileStatus::BudgetRefused, Error, {}};
}
