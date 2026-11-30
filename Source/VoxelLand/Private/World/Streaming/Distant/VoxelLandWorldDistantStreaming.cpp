#include "World/VoxelLandWorld.h"

#include "World/Streaming/Distant/VoxelLandDistantTileSink.h"

#if WITH_EDITOR
#include "Cooker/CookEvents.h"
#endif

#if !UE_SERVER
#include "VoxelLandDistantRenderSink.h"
#include "../Clipmap/VoxelLandClipmapRenderWork.h"
#include "Data/Meshing/VoxelLandMeshData.h"
#include "VoxelLandDistantStream.h"
#include "Materials/MaterialInterface.h"
#include "Rendering/Distant/VoxelLandDistantTerrainMaterial.h"
#include "Data/World/Streaming/VoxelLandWorldState.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Misc/App.h"
#endif

#if WITH_EDITOR
void AVoxelLandWorld::OnCookEvent(const UE::Cook::ECookEvent CookEvent, UE::Cook::FCookEventContext& Context)
{
	Super::OnCookEvent(CookEvent, Context);
	if (CookEvent == UE::Cook::ECookEvent::PlatformCookDependencies && !DistantTerrainMaterial.IsNull())
	{
		// The native default can be omitted from the actor's serialized properties.
		Context.AddRuntimeDependency(DistantTerrainMaterial.ToSoftObjectPath());
	}
}
#endif

void AVoxelLandWorld::ConfigureM17DistantStreaming()
{
#if !UE_SERVER
	check(IsInGameThread());
	if (!State || State->bServer || !State->M7Visual || !bEnableM17DistantTerrain || !FApp::CanEverRender()
		|| bIsEditorTerrainPreview)
	{
		return;
	}
	const FVoxelLandGenerator& Generator = *State->Generator;
	if (!Generator.SupportsDistantFiniteHeight() && !Generator.SupportsHeightClipmap())
	{
		return;
	}

	FVoxelLandDistantPlanSettings Settings;
	if (!FMath::IsFinite(M7HorizontalRadiusCm) || M7HorizontalRadiusCm < 1.0
		|| M7HorizontalRadiusCm >= double(FVoxelLandDistantPlanSettings::MaxRadiusCm))
	{
		return;
	}
	Settings.NearRadiusCm = FMath::CeilToInt64(M7HorizontalRadiusCm);
	Settings.FarRadiusCm = M17DistantRadiusCm;
	Settings.RingCount = M17DistantRingCount;
	if (Settings.FarRadiusCm <= Settings.NearRadiusCm || Settings.FarRadiusCm > Settings.MaxRadiusCm
		|| Settings.RingCount < 3 || Settings.RingCount > 4)
	{
		return;
	}
	Settings.NormalStepCm = FMath::RoundToInt(Generator.GetProfile().VoxelSizeCm);
	Settings.SourceRevision = ConfigurationEpoch;
	State->DistantStream = MakeUnique<FVoxelLandDistantStream>(Settings, State->Generator);
	State->DistantStream->SetAppearance(State->Appearance);
	if (UMaterialInterface* Material = DistantTerrainMaterial.LoadSynchronous();
		Material && FVoxelLandDistantTerrainMaterial::SupportsMaster(*Material))
	{
		State->DistantRenderSink = MakeShared<FVoxelLandDistantRenderSink>(*this, *Material);
		State->DistantStream->SetSink(State->DistantRenderSink);
		BindDistantTerrainForeground();
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("VoxelLand distant terrain requires a cooked masked horizon master: %s"),
			*DistantTerrainMaterial.ToSoftObjectPath().ToString());
	}
#endif
}

bool AVoxelLandWorld::SetM17DistantTileSink(TSharedPtr<IVoxelLandDistantTileSink> Sink)
{
#if !UE_SERVER
	check(IsInGameThread());
	if (HasM17DistantStreaming())
	{
		State->DistantStream->SetSink(MoveTemp(Sink));
		State->DistantRenderSink.Reset();
		return true;
	}
#endif
	return false;
}

void AVoxelLandWorld::BindDistantTerrainForeground()
{
#if !UE_SERVER
	if (State && State->DistantRenderSink)
	{
		State->DistantRenderSink->BindForeground(TerrainMaterial, GetSingleSurfaceTerrainMaterial());
	}
#endif
}

void AVoxelLandWorld::ApplyWorldOffset(const FVector& InOffset, const bool bWorldShift)
{
	if (bWorldShift)
	{
		InvalidateDistantTerrainCoverage();
	}
	Super::ApplyWorldOffset(InOffset, bWorldShift);
}

void AVoxelLandWorld::InvalidateDistantTerrainCoverage()
{
#if !UE_SERVER
	if (State && State->DistantRenderSink)
	{
		State->DistantRenderSink->InvalidateCoverage();
	}
#endif
}

void AVoxelLandWorld::AdvanceDistantTerrainCoverage()
{
#if !UE_SERVER
	if (!State || !State->DistantRenderSink || !State->M7Visual || !State->M7Visual->Published)
	{
		return;
	}

	FVoxelLandDistantRenderSink& Sink = *State->DistantRenderSink;
	Sink.AdvanceCoverage();
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	Sink.DrawDiagnostics(State->M7Visual->Published->Layout.Settings.ViewCm);
#endif
	if (!Sink.NeedsCoverage())
	{
		return;
	}

	const VoxelLandWorldPrivate::FM7VisualState& Visual = *State->M7Visual;
	const VoxelLandWorldPrivate::FM7RenderRevision& Revision = *Visual.Published;
	FVoxelLandDistantCoverageJob Job;
	Job.Request.LogicalViewCm = FVector2D(Revision.Layout.Settings.ViewCm.X, Revision.Layout.Settings.ViewCm.Y);
	Job.Request.NearRadiusCm = Revision.Layout.Settings.HorizontalRadiusCm;
	Job.Request.FadeWidthCm = FMath::Clamp(DistantTerrainFadeWidthCm, 0, 25000);
	Job.Foreground.Reserve(Revision.Draws.Num());
	Job.Request.LogicalHeightRangeCm = FVector2D(TNumericLimits<double>::Max(), TNumericLimits<double>::Lowest());
	for (const VoxelLandWorldPrivate::FM7Draw& Draw : Revision.Draws)
	{
		if (!Draw.Terrain || Draw.Terrain->Indices.IsEmpty())
		{
			continue;
		}
		const FVoxelLandChunkKey RegionKey{
			VoxelLandCoordinates::RegionOf(Draw.Key.Coordinate, State->RegionDimensions), Draw.Key.LOD};
		const AVoxelLandRegion* Region = Visual.Regions.FindRef(RegionKey).Get();
		if (Region && Region->IsChunkEffectivelyVisible(Draw.Key.Coordinate))
		{
			Job.Foreground.Add({FVector2D(Draw.LogicalOrigin.X, Draw.LogicalOrigin.Y), Draw.Terrain});
			if (Draw.Terrain->Bounds.IsValid)
			{
				Job.Request.LogicalHeightRangeCm.X =
					FMath::Min(Job.Request.LogicalHeightRangeCm.X, Draw.LogicalOrigin.Z + Draw.Terrain->Bounds.Min.Z);
				Job.Request.LogicalHeightRangeCm.Y =
					FMath::Max(Job.Request.LogicalHeightRangeCm.Y, Draw.LogicalOrigin.Z + Draw.Terrain->Bounds.Max.Z);
			}
		}
	}
	Sink.SubmitCoverage(MoveTemp(Job));
#endif
}

bool AVoxelLandWorld::HasM17DistantStreaming() const
{
#if !UE_SERVER
	check(IsInGameThread());
	return State && State->DistantStream.IsValid();
#else
	return false;
#endif
}
