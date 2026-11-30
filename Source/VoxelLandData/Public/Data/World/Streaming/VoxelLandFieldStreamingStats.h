#pragma once

#include "CoreMinimal.h"

struct FVoxelLandFieldStreamingStats
{
	int32 CollisionLeases = 0;
	int32 UniqueLeasedChunks = 0;
	int32 ReadyChunks = 0;
	int32 QueuedChunks = 0;
	int32 ActiveChunks = 0;
	int32 RenderDemandedChunks = 0;
	int32 PublishedClipmapLeaves = 0;
	int64 ResidentDensityBytes = 0;
	// LOD 0 output payload only. Worker scratch and visual jobs have separate lifetimes.
	int64 InFlightDensityPayloadUpperBoundBytes = 0;
	int64 FinitePrepassBytes = 0;
	// The reservation is process-wide and can outlive an individual terrain world.
	int64 FinitePrepassReservedBytes = 0;
	double ChunkSizeCm = 0.0;
	FIntVector LocalRenderCenter = FIntVector::ZeroValue;
	bool bHasLocalRenderCenter = false;
	bool bDataOnly = false;
};
