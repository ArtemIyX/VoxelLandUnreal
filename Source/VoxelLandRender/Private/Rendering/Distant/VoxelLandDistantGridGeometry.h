#pragma once

#include "CoreMinimal.h"
#include "DynamicMeshBuilder.h"

class FVoxelLandDistantGridGeometry final
{
public:
	static void Build(FIntPoint Cells, uint8 Edges, TArray<FDynamicMeshVertex>& Vertices, TArray<uint32>& Indices);

private:
	static uint32 AddVertex(TArray<FDynamicMeshVertex>& Vertices, FVector2f UV, FVector2f StitchUV);
	static uint32 AddStitchVertex(
		TArray<FDynamicMeshVertex>& Vertices, FIntPoint Cells, FVector2f GridPosition, FIntPoint StitchTexel);
};
