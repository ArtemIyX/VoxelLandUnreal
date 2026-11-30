#include "VoxelLandDistantGridIndexBuffer.h"

#include "RHIResourceUtils.h"

void FVoxelLandDistantGridIndexBuffer::InitRHI(FRHICommandListBase& RHICmdList)
{
	IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(RHICmdList, TEXT("VoxelLandDistantGridIndices"),
		EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource, MakeConstArrayView(Indices));
}
