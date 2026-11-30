#if !UE_SERVER
#include "VoxelLandDistantRenderSink.h"
#include "VoxelLandDistantCoverageTexture.h"
#include "VoxelLandDistantRenderPages.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Rendering/Components/VoxelLandChunkComponent.h"
#include "World/VoxelLandWorld.h"
#include "World/VoxelLandWorldCoordinates.h"

TRACE_DECLARE_INT_COUNTER(VoxelLandDistantPageBytes, TEXT("VoxelLand/Distant/PagePayloadBytes"));
TRACE_DECLARE_INT_COUNTER(VoxelLandDistantVisiblePages, TEXT("VoxelLand/Distant/VisiblePages"));

FVoxelLandDistantRenderSink::FVoxelLandDistantRenderSink(AVoxelLandWorld& World, UMaterialInterface& InMaster)
	: Owner(&World)
	, Master(&InMaster)
	, CoverageTexture(FVoxelLandDistantCoverageTexture::Create())
{
}

FVoxelLandDistantRenderSink::~FVoxelLandDistantRenderSink()
{
	Reset();
}

void FVoxelLandDistantRenderSink::CollectRetired()
{
	for (int32 Index = Retired.Num() - 1; Index >= 0; --Index)
	{
		if (Retired[Index].Fence->IsFenceComplete())
		{
			UsedBytes -= Retired[Index].Bytes;
			Retired.RemoveAtSwap(Index, 1, EAllowShrinking::No);
		}
	}
}

bool FVoxelLandDistantRenderSink::Stage(const uint64 Page, const FVoxelLandDistantTileGeometry::FPtr& Geometry,
	const FVoxelLandDistantTileAppearance::FPtr& Appearance)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantStage);
	check(IsInGameThread());
	CollectRetired();
	AVoxelLandWorld* Actor = Owner.Get();
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World || !Geometry || Staged.Contains(Page) || Staged.Num() + Retired.Num() >= MaxPages)
	{
		return false;
	}
	const int64 Bytes = FVoxelLandDistantRenderPages::EstimateBytes(*Geometry, Appearance.IsValid());
	if (Bytes > MaxPageBytes - UsedBytes)
	{
		return false;
	}
	const double OriginZ = (Geometry->MinHeightCm + Geometry->MaxHeightCm) * 0.5;
	const FVector LogicalOrigin(double(Geometry->AxisX[1]), double(Geometry->AxisY[1]), OriginZ);
	FVector LocalOrigin;
	if (!VoxelLandWorldCoordinates::ToLocal(LogicalOrigin, World->OriginLocation, LocalOrigin))
	{
		return false;
	}

	FVoxelLandDistantTileRenderData Data;
	if (!FVoxelLandDistantRenderPages::Build(*Geometry, Appearance.Get(), OriginZ, Data))
	{
		return false;
	}

	FVoxelLandDistantRenderPage Entry;
	Entry.Component.Reset(NewObject<UVoxelLandDistantTileComponent>(Actor));
	Entry.Geometry = Geometry;
	Entry.Visibility = MakeShared<TAtomic<bool>, ESPMode::ThreadSafe>(false);
	Entry.Bytes = Bytes;
	UVoxelLandDistantTileComponent& Component = *Entry.Component.Get();
	Component.SetPublicationVisibility(Entry.Visibility);
	if (!Component.SetTile(Data, *Master.Get()))
	{
		return false;
	}
	if (!BindMask(Component.GetMaterial(0)))
	{
		return false;
	}
	Actor->AddInstanceComponent(&Component);
	Component.SetWorldLocation(LocalOrigin);
	Component.RegisterComponentWithWorld(World);
	Entry.Fence = MakeUnique<FRenderCommandFence>();
	Entry.Fence->BeginFence();
	UsedBytes += Entry.Bytes;
	TRACE_COUNTER_SET(VoxelLandDistantPageBytes, UsedBytes);
	Staged.Add(Page, MoveTemp(Entry));
	return true;
}

bool FVoxelLandDistantRenderSink::Publish(const TConstArrayView<uint64> Pages)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantPublish);
	check(IsInGameThread());
	CollectRetired();
	TSet<uint64> Next;
	Next.Reserve(Pages.Num());
	TArray<FVoxelLandDistantRenderPage::FVisibility> Show;
	TArray<FVoxelLandDistantRenderPage::FVisibility> Hide;
	for (const uint64 Page : Pages)
	{
		const FVoxelLandDistantRenderPage* Entry = Staged.Find(Page);
		if (!Entry || !Entry->Fence->IsFenceComplete())
		{
			return false;
		}
		Next.Add(Page);
		if (!Visible.Contains(Page))
		{
			Show.Add(Entry->Visibility);
		}
	}
	for (const uint64 Page : Visible)
	{
		if (!Next.Contains(Page))
		{
			Hide.Add(Staged.FindChecked(Page).Visibility);
		}
	}
	InvalidateCoverage();
	UVoxelLandChunkComponent::CommitClipmapVisibility(MoveTemp(Show), MoveTemp(Hide));
	Visible = MoveTemp(Next);
	TRACE_COUNTER_SET(VoxelLandDistantVisiblePages, Visible.Num());
	return true;
}

void FVoxelLandDistantRenderSink::Retire(const uint64 Page)
{
	check(IsInGameThread());
	FVoxelLandDistantRenderPage Entry;
	if (!Staged.RemoveAndCopyValue(Page, Entry))
	{
		return;
	}
	if (Visible.Remove(Page) > 0)
	{
		UVoxelLandChunkComponent::CommitClipmapVisibility({}, {Entry.Visibility});
	}
	if (AVoxelLandWorld* Actor = Owner.Get())
	{
		Actor->RemoveInstanceComponent(Entry.Component.Get());
	}
	Entry.Component->DestroyComponent();
	Entry.Fence->BeginFence();
	Retired.Add(MoveTemp(Entry));
}

void FVoxelLandDistantRenderSink::Reset()
{
	check(IsInGameThread());
	InvalidateCoverage();
	TArray<uint64> Pages;
	Staged.GenerateKeyArray(Pages);
	for (const uint64 Page : Pages)
	{
		Retire(Page);
	}
	CollectRetired();
	TRACE_COUNTER_SET(VoxelLandDistantPageBytes, UsedBytes);
	TRACE_COUNTER_SET(VoxelLandDistantVisiblePages, 0);
}
#endif
