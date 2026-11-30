#include "VoxelLandDistantTileProxy.h"

#include "Rendering/Distant/VoxelLandDistantTileComponent.h"
#include "Materials/MaterialInterface.h"
#include "PrimitiveViewRelevance.h"
#include "SceneManagement.h"

FVoxelLandDistantTileProxy::FVoxelLandDistantTileProxy(UVoxelLandDistantTileComponent& Component, FIntPoint InCells,
	uint8 InEdges, TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> InVisibility)
	: FPrimitiveSceneProxy(&Component)
	, PublicationVisibility(MoveTemp(InVisibility))
	, MaterialProxy(Component.GetMaterial(0)->GetRenderProxy())
	, MaterialRelevance(Component.GetMaterial(0)->GetRelevance_Concurrent(GetScene().GetShaderPlatform()))
	, Cells(InCells)
	, Edges(InEdges)
{
}

void FVoxelLandDistantTileProxy::CreateRenderThreadResources(FRHICommandListBase& RHICmdList)
{
	Grid = FVoxelLandDistantGridResource::Acquire(RHICmdList, Cells, Edges, GetScene().GetFeatureLevel());
}

void FVoxelLandDistantTileProxy::DestroyRenderThreadResources()
{
	Grid.Reset();
}

void FVoxelLandDistantTileProxy::GetDynamicMeshElements(const TArray<const FSceneView*>& Views,
	const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const
{
	if (!Grid || !IsPublicationVisible() || ViewFamily.EngineShowFlags.Collision
		|| ViewFamily.EngineShowFlags.CollisionPawn || ViewFamily.EngineShowFlags.CollisionVisibility)
	{
		return;
	}
	for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
	{
		if (!(VisibilityMap & (1u << ViewIndex)))
		{
			continue;
		}
		FMeshBatch& Batch = Collector.AllocateMesh();
		Batch.VertexFactory = &Grid->Factory;
		Batch.MaterialRenderProxy = MaterialProxy;
		// The grid's +Z-facing winding follows the terrain mesh convention.
		Batch.ReverseCulling = !IsLocalToWorldDeterminantNegative();
		Batch.CastShadow = false;
		Batch.Type = PT_TriangleList;
		Batch.DepthPriorityGroup = SDPG_World;
		FMeshBatchElement& Element = Batch.Elements[0];
		Element.PrimitiveUniformBuffer = GetUniformBuffer();
		Element.IndexBuffer = &Grid->IndexBuffer;
		Element.FirstIndex = 0;
		Element.MinVertexIndex = 0;
		Element.MaxVertexIndex = Grid->VertexCount - 1;
		Element.NumPrimitives = Grid->IndexBuffer.Indices.Num() / 3;
		Collector.AddMesh(ViewIndex, Batch);
	}
}

bool FVoxelLandDistantTileProxy::IsPublicationVisible() const
{
	return !PublicationVisibility || PublicationVisibility->Load();
}

FPrimitiveViewRelevance FVoxelLandDistantTileProxy::GetViewRelevance(const FSceneView* View) const
{
	FPrimitiveViewRelevance Result;
	if (!IsPublicationVisible())
	{
		return Result;
	}
	Result.bDrawRelevance = IsShown(View);
	Result.bDynamicRelevance = true;
	Result.bRenderInMainPass = ShouldRenderInMainPass();
	Result.bUsesLightingChannels = GetLightingChannelMask() != GetDefaultLightingChannelMask();
	MaterialRelevance.SetPrimitiveViewRelevance(Result);
	return Result;
}

SIZE_T FVoxelLandDistantTileProxy::GetTypeHash() const
{
	static const uint8 TypeId = 0;
	return reinterpret_cast<SIZE_T>(&TypeId);
}

uint32 FVoxelLandDistantTileProxy::GetMemoryFootprint() const
{
	return sizeof(*this) + GetAllocatedSize();
}
