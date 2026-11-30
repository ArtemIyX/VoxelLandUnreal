#include "VoxelLandDistantStream.h"

#include "VoxelLandDistantStreamJob.h"
#include "VoxelLandDistantTilePlan.h"
#include "Data/Meshing/VoxelLandMaterialAppearance.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "World/Streaming/Distant/VoxelLandDistantTileSink.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

TRACE_DECLARE_INT_COUNTER(VoxelDistantActiveJobs, TEXT("VoxelLand/M17/ActiveJobs"));
TRACE_DECLARE_INT_COUNTER(VoxelDistantStagedPages, TEXT("VoxelLand/M17/StagedPages"));
TRACE_DECLARE_INT_COUNTER(VoxelDistantPublishedPages, TEXT("VoxelLand/M17/PublishedPages"));
TRACE_DECLARE_MEMORY_COUNTER(VoxelDistantCachedBytes, TEXT("VoxelLand/M17/CachedCpuBytes"));
TRACE_DECLARE_INT_COUNTER(VoxelDistantTerminalFailures, TEXT("VoxelLand/M17/TerminalTileFailures"));
TRACE_DECLARE_INT_COUNTER(VoxelDistantPublishedMissing, TEXT("VoxelLand/M17/PublishedMissingTiles"));

FVoxelLandDistantStream::FVoxelLandDistantStream(const FVoxelLandDistantPlanSettings& InSettings,
	const TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe>& InGenerator)
	: Settings(InSettings)
	, Generator(InGenerator)
	, FiniteGrid(Generator->GetM4HeightGrid())
{
	check(IsInGameThread());
}

FVoxelLandDistantStream::~FVoxelLandDistantStream()
{
	check(IsInGameThread());
	SetSink(nullptr);
	if (Job)
	{
		Job->bCancelled.Store(true);
		Future.Wait();
	}
	Job.Reset();
	CacheBytes = 0;
	TerminalFailures = 0;
	TraceUsage();
}

void FVoxelLandDistantStream::SetSink(TSharedPtr<IVoxelLandDistantTileSink> InSink)
{
	check(IsInGameThread());
	if (Sink == InSink)
	{
		return;
	}
	if (Sink)
	{
		Sink->Reset();
	}
	Sink = MoveTemp(InSink);
	Staged.Reset();
	Published.Reset();
	PublishedMissingTiles = 0;
	PublishedAppearanceRevision = 0;
	bNeedsPublication = Sink.IsValid();
	if (!Sink && Job)
	{
		Job->bCancelled.Store(true);
	}
}

void FVoxelLandDistantStream::SetAppearance(
	const TSharedPtr<const FVoxelLandMaterialAppearance, ESPMode::ThreadSafe>& InAppearance)
{
	check(IsInGameThread());
	if (!InAppearance && !DefaultAppearance)
	{
		DefaultAppearance = MakeShared<FVoxelLandMaterialAppearance, ESPMode::ThreadSafe>();
	}
	const TSharedPtr<const FVoxelLandMaterialAppearance, ESPMode::ThreadSafe>& Next =
		InAppearance ? InAppearance : DefaultAppearance;
	if (Next == AppearanceSource)
	{
		return;
	}

	AppearanceSource = Next;
	++AppearanceRevision;
	for (TPair<FVoxelLandDistantTileRequest, FVoxelLandDistantStreamCacheEntry>& Pair : Cache)
	{
		const int64 PriorBytes = Pair.Value.GetAllocatedSize();
		Pair.Value.Appearance.Reset();
		CacheBytes -= PriorBytes - Pair.Value.GetAllocatedSize();
	}
	ClearStage();
	bNeedsPublication = true;
}

void FVoxelLandDistantStream::UpdateView(const FVector& LogicalView)
{
	check(IsInGameThread());
	if (!Sink)
	{
		return;
	}
	FInt64Point AnchorCm;
	if (!FVoxelLandDistantTilePlan::TrySnap(LogicalView, AnchorCm))
	{
		LastAnchorCm.Reset();
		InvalidateDemand();
		return;
	}
	if (LastAnchorCm && LastAnchorCm.GetValue() == AnchorCm)
	{
		return;
	}
	LastAnchorCm = AnchorCm;
	TArray<FVoxelLandDistantTileRequest> Requests;
	if (!FVoxelLandDistantTilePlan::Build(AnchorCm, Settings, FiniteGrid.Get(), Requests))
	{
		InvalidateDemand();
		return;
	}

	bHasPlan = true;
	Desired = MoveTemp(Requests);
	Wanted.Reset();
	Wanted.Reserve(Desired.Num());
	for (const FVoxelLandDistantTileRequest& Request : Desired)
	{
		Wanted.Add(Request);
		if (FVoxelLandDistantStreamCacheEntry* Entry = Cache.Find(Request))
		{
			Entry->Touch = ++Touch;
		}
	}
	if (Job && !Wanted.Contains(Job->Request))
	{
		Job->bCancelled.Store(true);
	}
	RetireUnwantedStage();
	bNeedsPublication = true;
}

void FVoxelLandDistantStream::Advance()
{
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_M17AdvanceStreaming);
	AcceptCompletion();
	if (!Sink || !AppearanceSource || !bHasPlan)
	{
		TraceUsage();
		return;
	}
	StageReady();
	TryPublish();
	Dispatch();
	TraceUsage();
}

void FVoxelLandDistantStream::TraceUsage() const
{
	TRACE_COUNTER_SET(VoxelDistantActiveJobs, int32(Job.IsValid()));
	TRACE_COUNTER_SET(VoxelDistantStagedPages, Staged.Num());
	TRACE_COUNTER_SET(VoxelDistantPublishedPages, Published.Num());
	TRACE_COUNTER_SET(VoxelDistantCachedBytes, CacheBytes);
	TRACE_COUNTER_SET(VoxelDistantTerminalFailures, TerminalFailures);
	TRACE_COUNTER_SET(VoxelDistantPublishedMissing, PublishedMissingTiles);
}

void FVoxelLandDistantStream::RetireUnwantedStage()
{
	for (TMap<FVoxelLandDistantTileRequest, uint64>::TIterator It = Staged.CreateIterator(); It; ++It)
	{
		if (!Wanted.Contains(It.Key()))
		{
			Sink->Retire(It.Value());
			It.RemoveCurrent();
		}
	}
}

void FVoxelLandDistantStream::InvalidateDemand()
{
	if (Job)
	{
		Job->bCancelled.Store(true);
	}
	bHasPlan = false;
	Wanted.Reset();
	Desired.Reset();
	ClearStage();
	bNeedsPublication = false;
}

void FVoxelLandDistantStream::ClearStage()
{
	if (Sink)
	{
		for (const TPair<FVoxelLandDistantTileRequest, uint64>& Entry : Staged)
		{
			Sink->Retire(Entry.Value);
		}
	}
	Staged.Reset();
}

const uint64* FVoxelLandDistantStream::FindPage(const FVoxelLandDistantTileRequest& Request) const
{
	if (const uint64* Page = Staged.Find(Request))
	{
		return Page;
	}
	return PublishedAppearanceRevision == AppearanceRevision ? Published.Find(Request) : nullptr;
}

void FVoxelLandDistantStream::StageReady()
{
	int32 RemainingStages = MaxStagesPerFrame;
	int64 RemainingBytes = MaxStageBytesPerFrame;
	for (const FVoxelLandDistantTileRequest& Request : Desired)
	{
		const FVoxelLandDistantStreamCacheEntry* Entry = Cache.Find(Request);
		if (FindPage(Request) || !Entry || !Entry->Appearance
			|| Entry->Appearance->AppearanceRevision != AppearanceRevision)
		{
			continue;
		}
		const int64 Bytes = Entry->GetAllocatedSize();
		if (Bytes > RemainingBytes || !Sink->Stage(NextPage + 1, Entry->Geometry, Entry->Appearance))
		{
			return;
		}
		Staged.Add(Request, ++NextPage);
		RemainingBytes -= Bytes;
		if (--RemainingStages == 0)
		{
			return;
		}
	}
}

void FVoxelLandDistantStream::TryPublish()
{
	if (!bNeedsPublication)
	{
		return;
	}
	TArray<uint64> Pages;
	Pages.Reserve(Desired.Num());
	TMap<FVoxelLandDistantTileRequest, uint64> NextPublished;
	NextPublished.Reserve(Desired.Num());
	for (const FVoxelLandDistantTileRequest& Request : Desired)
	{
		// FindPage also accepts an already published page with the same source, topology and appearance.
		if (const uint64* Page = FindPage(Request))
		{
			NextPublished.Add(Request, *Page);
			Pages.Add(*Page);
			continue;
		}
		const FVoxelLandDistantStreamCacheEntry* Entry = Cache.Find(Request);
		if (!Entry || !Entry->IsTerminalFailure(AppearanceRevision))
		{
			return;
		}
	}
	if (!Sink->Publish(Pages))
	{
		return;
	}

	TMap<FVoxelLandDistantTileRequest, uint64> Old = MoveTemp(Published);
	Published = MoveTemp(NextPublished);
	PublishedMissingTiles = Desired.Num() - Published.Num();
	PublishedAppearanceRevision = AppearanceRevision;
	Staged.Reset();
	bNeedsPublication = false;
	for (const TPair<FVoxelLandDistantTileRequest, uint64>& Entry : Old)
	{
		if (Published.FindRef(Entry.Key) != Entry.Value)
		{
			Sink->Retire(Entry.Value);
		}
	}
}
