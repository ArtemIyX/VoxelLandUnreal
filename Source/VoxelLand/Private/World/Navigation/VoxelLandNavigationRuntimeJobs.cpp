#include "VoxelLandNavigationRuntime.h"

#include "Async/Async.h"
#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"
#include "VoxelLandNavigationCancellation.h"
#include "VoxelLandNavigationWorker.h"
#include "World/Collision/VoxelLandCollisionWorldView.h"
#include "World/VoxelLandWorld.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

class FVoxelLandNavigationQueueOrder final
{
public:
	FVoxelLandNavigationQueueOrder(const TMap<uint64, FVoxelLandNavigationTileRecord>& InTiles, uint64 InTickIndex)
		: Tiles(InTiles)
		, TickIndex(InTickIndex)
	{
	}

	static int64 EstimateResultBytes(const FVoxelLandNavigationTileLayout& Layout)
	{
		const FInt64Vector Dimensions = FInt64Vector(Layout.SampleDimensions) - FInt64Vector(1);
		const int64 Cells = Dimensions.X * Dimensions.Y * Dimensions.Z;
		constexpr int64 MaxIndicesPerCell = 18;
		const int64 Indices =
			FMath::Min(Cells * MaxIndicesPerCell, int64(FVoxelLandNavigationTileExtractor::MaxOutputIndices));
		const int64 Vertices = FMath::Min(Cells, Indices);
		return sizeof(FVoxelLandNavigationTileGeometry) + Vertices * sizeof(FIntVector) + Indices * sizeof(uint32);
	}

	bool operator()(uint64 A, uint64 B) const
	{
		const int32 ScoreA = Score(Tiles.FindChecked(A));
		const int32 ScoreB = Score(Tiles.FindChecked(B));
		return ScoreA != ScoreB ? ScoreA > ScoreB : A < B;
	}

private:
	int32 Score(const FVoxelLandNavigationTileRecord& Tile) const
	{
		constexpr int32 PriorityLimit = 16;
		constexpr uint64 TicksPerAgeStep = 4;
		constexpr uint64 MaxAgeScore = 64;
		return FMath::Clamp(Tile.Priority, -PriorityLimit, PriorityLimit)
			 + static_cast<int32>(FMath::Min((TickIndex - Tile.QueuedAtTick) / TicksPerAgeStep, MaxAgeScore));
	}

	const TMap<uint64, FVoxelLandNavigationTileRecord>& Tiles;
	uint64 TickIndex;
};

void FVoxelLandNavigationRuntime::Advance(AVoxelLandWorld& World)
{
	if (Tiles.IsEmpty())
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_AdvanceNavigationDemand);
	++TickIndex;
	PublishCompletions(World);
	StartWorkers(World);
}

void FVoxelLandNavigationRuntime::PublishCompletions(AVoxelLandWorld& World)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_PublishNavigationTiles);
	constexpr int32 MaxPublicationsPerTick = 2;
	int32 Published = 0;
	for (FTileMap::TIterator It = Tiles.CreateIterator(); It && Published < MaxPublicationsPerTick; ++It)
	{
		FVoxelLandNavigationTileRecord& Tile = It.Value();
		if (!Tile.Job.IsReady())
		{
			continue;
		}
		++Published;
		Complete(World, Tile, Tile.Job.Consume());
		if (Tile.OwnerCount == 0)
		{
			It.RemoveCurrent();
		}
	}
}

void FVoxelLandNavigationRuntime::Complete(
	AVoxelLandWorld& World, FVoxelLandNavigationTileRecord& Tile, FVoxelLandNavigationJobResult&& Done)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	const bool bWasCancelled = (*Tile.Cancellation)() || Done.Result.Status == EStatus::Cancelled;
	Tile.Cancellation.Reset();
	Totals.CancelledJobs += bWasCancelled;
	if (Tile.OwnerCount == 0 || Done.ConfigurationEpoch != World.ConfigurationEpoch
		|| Done.ContentKey != Tile.Layout.ContentKey)
	{
		++Totals.StaleResults;
		ReleaseLease(World, Tile);
		Tile.Result = {EStatus::Stale, {}, {}};
		return;
	}
	if (bWasCancelled)
	{
		// A consumer requested this exact content again while its retired worker was still cancelling.
		Tile.QueuedAtTick = TickIndex;
		return;
	}
	if (!Done.Geometry)
	{
		ReleaseLease(World, Tile);
		Tile.Result = MoveTemp(Done.Result);
		return;
	}
	const int64 Bytes = sizeof(FVoxelLandNavigationTileGeometry)
					  + static_cast<int64>(Done.Geometry->VerticesQ.GetAllocatedSize())
					  + static_cast<int64>(Done.Geometry->Indices.GetAllocatedSize());
	if (Bytes > MaxGeometryBytes)
	{
		ReleaseLease(World, Tile);
		Tile.Result = Refuse(TEXT("One navigation tile exceeds the entire retained cache budget."));
		return;
	}
	if (Bytes > MaxGeometryBytes - GeometryBytes)
	{
		// Preserve the admitted source and wait for at least the measured output size before retrying.
		++Totals.BudgetRefusals;
		Tile.RequiredGeometryAllowance = Bytes;
		Tile.Result = {EStatus::Pending, TEXT("Waiting for navigation geometry cache capacity."), {}};
		return;
	}
	ReleaseLease(World, Tile);
	Tile.Result = MoveTemp(Done.Result);
	Tile.Geometry = MoveTemp(Done.Geometry);
	Tile.GeometryBytes = Bytes;
	GeometryBytes += Bytes;
	++Totals.PublishedTiles;
}

void FVoxelLandNavigationRuntime::StartWorkers(AVoxelLandWorld& World)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	int32 Active = 0;
	int64 ActiveGeometryAllowance = 0;
	TArray<uint64, TInlineAllocator<MaxPinnedTiles>> Candidates;
	for (const TPair<uint64, FVoxelLandNavigationTileRecord>& Entry : Tiles)
	{
		if (Entry.Value.Job.IsValid())
		{
			++Active;
			ActiveGeometryAllowance += FMath::Max(Entry.Value.RequiredGeometryAllowance,
				FVoxelLandNavigationQueueOrder::EstimateResultBytes(Entry.Value.Layout));
		}
		if (Entry.Value.OwnerCount != 0 && Entry.Value.Lease.IsValid() && !Entry.Value.Job.IsValid())
		{
			Candidates.Add(Entry.Key);
		}
	}
	Candidates.Sort(FVoxelLandNavigationQueueOrder(Tiles, TickIndex));
	for (uint64 Key : Candidates)
	{
		if (Active >= FVoxelLandNavigationCancellation::MaxOutstandingJobs
			|| !FVoxelLandNavigationCancellation::HasSlot())
		{
			break;
		}
		FVoxelLandNavigationTileRecord& Tile = Tiles.FindChecked(Key);
		const int64 Allowance = FMath::Max(
			Tile.RequiredGeometryAllowance, FVoxelLandNavigationQueueOrder::EstimateResultBytes(Tile.Layout));
		if (Allowance > MaxGeometryBytes - GeometryBytes - ActiveGeometryAllowance)
		{
			if (Tile.Result.Error.IsEmpty())
			{
				Tile.Result.Error = TEXT("Waiting for navigation geometry cache capacity.");
			}
			continue;
		}
		Tile.Result.Error.Reset();
		FVoxelLandCollisionWorldView View;
		EVoxelLandCollisionFootprintReadiness Readiness;
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_CaptureNavigationField);
			Readiness = World.CaptureCompleteCollisionView(Tile.Lease, View);
		}
		if (Readiness == EVoxelLandCollisionFootprintReadiness::Pending)
		{
			continue;
		}
		if (Readiness != EVoxelLandCollisionFootprintReadiness::Ready)
		{
			Tile.Result = {EStatus::Failed, TEXT("The completed navigation field could not be captured."), {}};
			ReleaseLease(World, Tile);
			continue;
		}
		Tile.Cancellation = FVoxelLandNavigationCancellation::TryAcquire();
		if (!Tile.Cancellation)
		{
			break;
		}
		Tile.Job =
			Async(EAsyncExecution::ThreadPool, FVoxelLandNavigationWorker(View.Field.ToSharedRef(), Tile.Layout,
												   Tile.Cancellation.ToSharedRef(), View.GetConfigurationEpoch()));
		++Active;
		ActiveGeometryAllowance += Allowance;
		++Totals.WorkerStarts;
	}
}

void FVoxelLandNavigationRuntime::Shutdown(AVoxelLandWorld& World)
{
	for (TPair<uint64, FVoxelLandNavigationTileRecord>& Entry : Tiles)
	{
		if (Entry.Value.Cancellation)
		{
			Entry.Value.Cancellation->Cancel();
		}
		ReleaseLease(World, Entry.Value);
	}
	// A detached task owns its cancellation slot and immutable field until it actually exits.
	Tiles.Reset();
	Consumers.Reset();
	GeometryBytes = 0;
}
