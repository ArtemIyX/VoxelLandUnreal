#if !UE_SERVER
#include "VoxelLandDistantRenderSink.h"

#include "VoxelLandDistantCoverageTexture.h"
#include "VoxelLandDistantRenderPages.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Rendering/Materials/VoxelLandTerrainHandoffParameters.h"
#include "World/VoxelLandWorld.h"

TRACE_DECLARE_INT_COUNTER(VoxelLandDistantCoverageRevision, TEXT("VoxelLand/Distant/CoverageTicket"));

bool FVoxelLandDistantRenderSink::BindMask(UMaterialInterface* Material) const
{
	UMaterialInstanceDynamic* Instance = Cast<UMaterialInstanceDynamic>(Material);
	if (!CoverageTexture.IsValid() || !Instance || Instance->GetBlendMode() != BLEND_Masked)
	{
		return false;
	}
	const FName Parameter = FVoxelLandTerrainHandoffParameters::Mask;
	UTexture* Current = nullptr;
	if (!Instance->GetTextureParameterValue(FMaterialParameterInfo(Parameter), Current))
	{
		return false;
	}
	Instance->SetTextureParameterValue(Parameter, CoverageTexture.Get());
	return true;
}

void FVoxelLandDistantRenderSink::BindForeground(UMaterialInterface* Blend, UMaterialInterface* Single)
{
	const bool bBlend = BindMask(Blend);
	const bool bSingle = !Single || BindMask(Single);
	bCanFadeForeground = bBlend && bSingle;
	InvalidateCoverage();
}

void FVoxelLandDistantRenderSink::InvalidateCoverage()
{
	check(IsInGameThread());
	CoverageTicket->Store(CoverageTicket->Load() + 1);
	LastAppliedCoverage = 0;
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	DebugCoverage.Reset();
#endif
	if (CoverageTexture.IsValid())
	{
		FVoxelLandDistantCoverageTexture::Invalidate(*CoverageTexture.Get());
	}
}

bool FVoxelLandDistantRenderSink::NeedsCoverage() const
{
	return CoverageTexture.IsValid() && !Visible.IsEmpty() && !CoverageTask.IsSet()
		&& LastCoverageRequest != CoverageTicket->Load();
}

void FVoxelLandDistantRenderSink::SubmitCoverage(FVoxelLandDistantCoverageJob&& Job)
{
	check(IsInGameThread());
	if (!NeedsCoverage())
	{
		return;
	}

	Job.ReadyDistant.Reserve(Visible.Num());
	for (const uint64 Page : Visible)
	{
		const FVoxelLandDistantTileGeometry& Geometry = *Staged.FindChecked(Page).Geometry;
		const TArray<int64>& X = Geometry.AxisX;
		const TArray<int64>& Y = Geometry.AxisY;
		Job.ReadyDistant.Emplace(X[1], Y[1], X[X.Num() - 2], Y[Y.Num() - 2]);
		Job.Request.LogicalHeightRangeCm.X = FMath::Min(
			Job.Request.LogicalHeightRangeCm.X, Geometry.MinHeightCm - FVoxelLandDistantRenderPages::BackingInsetCm);
		Job.Request.LogicalHeightRangeCm.Y = FMath::Max(Job.Request.LogicalHeightRangeCm.Y, Geometry.MaxHeightCm);
	}
	LastCoverageRequest = CoverageTicket->Load();
	Job.CurrentTicket = CoverageTicket;
	Job.Request.Ticket = LastCoverageRequest;
	if (!bCanFadeForeground)
	{
		Job.Request.FadeWidthCm = 0;
	}
	CoverageTask.Emplace(
		UE::Tasks::Launch(UE_SOURCE_LOCATION, MoveTemp(Job), UE::Tasks::ETaskPriority::BackgroundNormal));
}

void FVoxelLandDistantRenderSink::AdvanceCoverage()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantAdvanceCoverage);
	check(IsInGameThread());
	CollectRetired();
	const AVoxelLandWorld* Actor = Owner.Get();
	const UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	if (LastWorldOrigin.IsSet() && LastWorldOrigin.GetValue() != World->OriginLocation)
	{
		InvalidateCoverage();
	}
	LastWorldOrigin = World->OriginLocation;
	if (!CoverageTask.IsSet() || !CoverageTask->IsCompleted())
	{
		return;
	}

	const FVoxelLandDistantCoverageSnapshot::FPtr Snapshot = CoverageTask->GetResult();
	CoverageTask.Reset();
	if (!Snapshot || Snapshot->Ticket != CoverageTicket->Load() || !CoverageTexture.IsValid())
	{
		return;
	}
	if (FVoxelLandDistantCoverageTexture::Upload(*CoverageTexture.Get(), Snapshot->Frame, Snapshot->Page,
			World->OriginLocation, Snapshot->LogicalHeightRangeCm))
	{
		LastAppliedCoverage = Snapshot->Ticket;
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
		DebugCoverage = Snapshot;
#endif
		TRACE_COUNTER_SET(VoxelLandDistantCoverageRevision, LastAppliedCoverage);
	}
}

FString FVoxelLandDistantRenderSink::Describe(const FVector2D& View, const double RadiusCm) const
{
	constexpr double ProbeDistance = 0.95;
	const double Offset = RadiusCm * ProbeDistance;
	const FVector2D Probes[] = {View + FVector2D(Offset, 0.0), View - FVector2D(Offset, 0.0),
		View + FVector2D(0.0, Offset), View - FVector2D(0.0, Offset)};
	int32 Reached = 0;
	for (const FVector2D& Probe : Probes)
	{
		for (const uint64 Page : Visible)
		{
			const FVoxelLandDistantTileGeometry& Tile = *Staged.FindChecked(Page).Geometry;
			if (Probe.X >= double(Tile.AxisX[1]) && Probe.Y >= double(Tile.AxisY[1])
				&& Probe.X <= double(Tile.AxisX[Tile.AxisX.Num() - 2])
				&& Probe.Y <= double(Tile.AxisY[Tile.AxisY.Num() - 2]))
			{
				++Reached;
				break;
			}
		}
	}
	return FString::Printf(TEXT("horizon=%d mask=%llu fade=%d horizonProbes=%d/4 horizonBytes=%lld"), Visible.Num(),
		LastAppliedCoverage, bCanFadeForeground ? 1 : 0, Reached, UsedBytes);
}
#endif
