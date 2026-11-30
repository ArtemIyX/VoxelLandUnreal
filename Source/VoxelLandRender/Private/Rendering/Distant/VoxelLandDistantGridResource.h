#pragma once

#include "VoxelLandDistantGridIndexBuffer.h"
#include "LocalVertexFactory.h"
#include "StaticMeshResources.h"

class FVoxelLandDistantGridResource final
{
public:
	using FPtr = TSharedPtr<FVoxelLandDistantGridResource, ESPMode::NotThreadSafe>;

	static FPtr Acquire(
		FRHICommandListBase& RHICmdList, FIntPoint Cells, uint8 Edges, ERHIFeatureLevel::Type FeatureLevel);

	FVoxelLandDistantGridResource(uint32 InKey, ERHIFeatureLevel::Type FeatureLevel);
	~FVoxelLandDistantGridResource();

	FLocalVertexFactory Factory;
	FVoxelLandDistantGridIndexBuffer IndexBuffer;
	int32 VertexCount = 0;

private:
	using FCache = TMap<uint32, TWeakPtr<FVoxelLandDistantGridResource, ESPMode::NotThreadSafe>>;
	static FCache& GetCache();
	void Init(FRHICommandListBase& RHICmdList, FIntPoint Cells, uint8 Edges);

	FStaticMeshVertexBuffers Buffers;
	uint32 Key;
};
