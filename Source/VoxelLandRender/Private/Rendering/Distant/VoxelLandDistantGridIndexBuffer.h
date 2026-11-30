#pragma once

#include "RenderResource.h"

class FVoxelLandDistantGridIndexBuffer final : public FIndexBuffer
{
public:
	TArray<uint32> Indices;

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
};
