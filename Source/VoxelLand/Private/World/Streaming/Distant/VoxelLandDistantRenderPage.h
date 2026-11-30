#pragma once

#include "Data/DistantTerrain/VoxelLandDistantTileGeometry.h"
#include "Rendering/Distant/VoxelLandDistantTileComponent.h"
#include "RenderCommandFence.h"
#include "UObject/StrongObjectPtr.h"

struct FVoxelLandDistantRenderPage
{
	using FVisibility = TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe>;

	TStrongObjectPtr<UVoxelLandDistantTileComponent> Component;
	FVoxelLandDistantTileGeometry::FPtr Geometry;
	FVisibility Visibility;
	TUniquePtr<FRenderCommandFence> Fence;
	int64 Bytes = 0;
};
