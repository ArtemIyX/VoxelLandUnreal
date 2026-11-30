#include "VoxelLandDistantStream.h"

#include "VoxelLandDistantStreamJob.h"
#include "Data/Meshing/VoxelLandMaterialAppearance.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "Async/Async.h"

bool FVoxelLandDistantStream::MakeCacheRoom()
{
	while (Cache.Num() >= MaxCacheEntries || CacheBytes > MaxCpuBytes - ReservedJobBytes)
	{
		const FVoxelLandDistantTileRequest* Evict = nullptr;
		uint64 Oldest = MAX_uint64;
		for (const TPair<FVoxelLandDistantTileRequest, FVoxelLandDistantStreamCacheEntry>& Pair : Cache)
		{
			if (Pair.Value.Touch < Oldest && !Wanted.Contains(Pair.Key))
			{
				Evict = &Pair.Key;
				Oldest = Pair.Value.Touch;
			}
		}
		if (!Evict)
		{
			return false;
		}
		const FVoxelLandDistantTileRequest Key = *Evict;
		CacheBytes -= Cache.FindChecked(Key).GetAllocatedSize();
		Cache.Remove(Key);
	}
	return true;
}

void FVoxelLandDistantStream::Dispatch()
{
	if (Job)
	{
		return;
	}
	for (const FVoxelLandDistantTileRequest& Request : Desired)
	{
		const FVoxelLandDistantStreamCacheEntry* Entry = Cache.Find(Request);
		const bool bHasResult = Entry
							 && (Entry->IsTerminalFailure(AppearanceRevision)
								 || (Entry->Appearance && Entry->Appearance->AppearanceRevision == AppearanceRevision));
		if (FindPage(Request) || bHasResult)
		{
			continue;
		}
		if (!MakeCacheRoom())
		{
			return;
		}
		Entry = Cache.Find(Request);
		TSharedRef<FVoxelLandDistantStreamJob, ESPMode::ThreadSafe> Work =
			MakeShared<FVoxelLandDistantStreamJob, ESPMode::ThreadSafe>();
		Work->Request = Request;
		Work->Generator = Generator;
		Work->FiniteGrid = FiniteGrid;
		Work->AppearanceSource = AppearanceSource;
		Work->AppearanceRevision = AppearanceRevision;
		if (Entry)
		{
			Work->Geometry = Entry->Geometry;
		}
		Job = Work;
		Future = Async(EAsyncExecution::ThreadPool, [Work] { Work->Run(); });
		return;
	}
}

void FVoxelLandDistantStream::AcceptCompletion()
{
	if (!Job || !Future.IsReady())
	{
		return;
	}
	Future.Get();
	TSharedPtr<FVoxelLandDistantStreamJob, ESPMode::ThreadSafe> Done = MoveTemp(Job);
	if (Done->bCancelled.Load() || !Wanted.Contains(Done->Request))
	{
		return;
	}

	FVoxelLandDistantStreamCacheEntry& Entry = Cache.FindOrAdd(Done->Request);
	const int64 PriorBytes = Entry.GetAllocatedSize();
	Entry.Touch = ++Touch;
	Entry.bGeometryFailed = !!Done->GeometryError || !Done->Geometry;
	Entry.Geometry = MoveTemp(Done->Geometry);
	if (Done->AppearanceRevision == AppearanceRevision)
	{
		Entry.Appearance = MoveTemp(Done->Appearance);
		Entry.FailedAppearanceRevision = Done->AppearanceError || !Entry.Appearance ? AppearanceRevision : 0;
	}
	const int64 NewBytes = Entry.GetAllocatedSize();
	if (NewBytes > ReservedJobBytes || CacheBytes - PriorBytes + NewBytes > MaxCpuBytes)
	{
		CacheBytes -= PriorBytes;
		Entry = {};
		Entry.bGeometryFailed = true;
		Entry.Touch = ++Touch;
		RecordTileFailure(Done->Request, TEXT("CPU tile payload exceeded the streaming budget"));
		return;
	}
	CacheBytes += NewBytes - PriorBytes;
	if (Entry.IsTerminalFailure(AppearanceRevision))
	{
		const FString& Message = Entry.bGeometryFailed ? Done->GeometryError.Message : Done->AppearanceError.Message;
		RecordTileFailure(Done->Request, Message);
	}
}

void FVoxelLandDistantStream::RecordTileFailure(const FVoxelLandDistantTileRequest& Request, const FString& Message)
{
	if (++TerminalFailures == 1)
	{
		UE_LOG(LogTemp, Warning, TEXT("M17 tile (%lld,%lld) at LOD %u failed: %s"), Request.Key.Coordinate.X,
			Request.Key.Coordinate.Y, uint32(Request.Key.Lod),
			Message.IsEmpty() ? TEXT("No tile payload returned") : *Message);
	}
}
