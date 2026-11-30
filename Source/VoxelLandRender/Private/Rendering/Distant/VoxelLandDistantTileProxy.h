#pragma once

#include "VoxelLandDistantGridResource.h"
#include "Materials/MaterialRelevance.h"
#include "PrimitiveSceneProxy.h"

class UVoxelLandDistantTileComponent;

class FVoxelLandDistantTileProxy final : public FPrimitiveSceneProxy
{
public:
	FVoxelLandDistantTileProxy(UVoxelLandDistantTileComponent& Component, FIntPoint InCells, uint8 InEdges,
		TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> InVisibility);

	virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override;
	virtual void DestroyRenderThreadResources() override;
	virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily,
		uint32 VisibilityMap, FMeshElementCollector& Collector) const override;
	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override;
	virtual SIZE_T GetTypeHash() const override;
	virtual uint32 GetMemoryFootprint() const override;

private:
	bool IsPublicationVisible() const;

	FVoxelLandDistantGridResource::FPtr Grid;
	TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> PublicationVisibility;
	const FMaterialRenderProxy* MaterialProxy;
	FMaterialRelevance MaterialRelevance;
	FIntPoint Cells;
	uint8 Edges;
};
