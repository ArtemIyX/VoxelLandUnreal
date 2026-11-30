#include "VoxelLandDistantGridResource.h"

#include "VoxelLandDistantGridGeometry.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RenderingThread.h"

FVoxelLandDistantGridResource::FCache& FVoxelLandDistantGridResource::GetCache()
{
	check(IsInRenderingThread());
	static FCache Cache;
	return Cache;
}

FVoxelLandDistantGridResource::FPtr FVoxelLandDistantGridResource::Acquire(
	FRHICommandListBase& RHICmdList, FIntPoint Cells, uint8 Edges, ERHIFeatureLevel::Type FeatureLevel)
{
	const uint32 Key = static_cast<uint32>(Cells.X) | (static_cast<uint32>(Cells.Y) << 8)
					 | (static_cast<uint32>(Edges) << 16) | (static_cast<uint32>(FeatureLevel) << 24);
	FCache& Cache = GetCache();
	if (const TWeakPtr<FVoxelLandDistantGridResource, ESPMode::NotThreadSafe>* Existing = Cache.Find(Key))
	{
		if (FPtr Grid = Existing->Pin())
		{
			return Grid;
		}
	}

	FPtr Grid = MakeShared<FVoxelLandDistantGridResource, ESPMode::NotThreadSafe>(Key, FeatureLevel);
	Grid->Init(RHICmdList, Cells, Edges);
	Cache.Add(Key, Grid);
	return Grid;
}

FVoxelLandDistantGridResource::FVoxelLandDistantGridResource(uint32 InKey, ERHIFeatureLevel::Type FeatureLevel)
	: Factory(FeatureLevel, "VoxelLandDistantGrid")
	, Key(InKey)
{
}

FVoxelLandDistantGridResource::~FVoxelLandDistantGridResource()
{
	check(IsInRenderingThread());
	GetCache().Remove(Key);
	Factory.ReleaseResource();
	IndexBuffer.ReleaseResource();
	Buffers.PositionVertexBuffer.ReleaseResource();
	Buffers.StaticMeshVertexBuffer.ReleaseResource();
	Buffers.ColorVertexBuffer.ReleaseResource();
}

void FVoxelLandDistantGridResource::Init(FRHICommandListBase& RHICmdList, FIntPoint Cells, uint8 Edges)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantGridBuildRT);
	TArray<FDynamicMeshVertex> Vertices;
	FVoxelLandDistantGridGeometry::Build(Cells, Edges, Vertices, IndexBuffer.Indices);
	VertexCount = Vertices.Num();
	Buffers.StaticMeshVertexBuffer.SetUseFullPrecisionUVs(true);
	constexpr uint32 TexCoords = 2;
	Buffers.InitFromDynamicVertex(RHICmdList, &Factory, Vertices, TexCoords);
	IndexBuffer.InitResource(RHICmdList);
}
