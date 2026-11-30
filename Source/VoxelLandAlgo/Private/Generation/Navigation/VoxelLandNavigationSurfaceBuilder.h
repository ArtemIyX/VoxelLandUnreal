#pragma once

#include "CoreMinimal.h"
#include "Data/Navigation/VoxelLandNavigationTileResult.h"

class FVoxelLandCollisionField;
struct FVoxelLandNavigationTileGeometry;
struct FVoxelLandNavigationTileLayout;

class FVoxelLandNavigationSurfaceBuilder final
{
public:
	FVoxelLandNavigationSurfaceBuilder(
		const FVoxelLandCollisionField& InField, const FVoxelLandNavigationTileLayout& InLayout);
	FVoxelLandNavigationTileResult Build(FVoxelLandNavigationTileGeometry& Out, TFunctionRef<bool()> IsCancelled);

private:
	FVoxelLandNavigationTileResult ReadSamples(TFunctionRef<bool()> IsCancelled);
	bool CollectCellVertices(TFunctionRef<bool()> IsCancelled);
	FVoxelLandNavigationTileResult EmitFaces(FVoxelLandNavigationTileGeometry& Out, TFunctionRef<bool()> IsCancelled);
	EVoxelLandNavigationTileStatus EmitFace(
		const FIntVector& Point, int32 Axis, FVoxelLandNavigationTileGeometry& Out, TArray<uint32>& Border);
	bool AppendTriangle(
		const FIntVector& Ids, bool bCore, FVoxelLandNavigationTileGeometry& Out, TArray<uint32>& Border);
	uint32 MapVertex(int32 Index, FVoxelLandNavigationTileGeometry& Out);
	FIntVector FindMixedCellVertex(const FIntVector& Cell, const int16 (&Corners)[8]) const;
	FInt64Vector GetSamplePosition(const FIntVector& Point) const;
	static int32 Flatten(const FIntVector& Point, const FIntVector& Dimensions);
	static FIntVector GetCorner(int32 Index);
	static bool HasArea(const FIntVector& A, const FIntVector& B, const FIntVector& C);

	const FVoxelLandCollisionField& Field;
	const FVoxelLandNavigationTileLayout& Layout;
	FIntVector CellDimensions;
	TArray<int16> Samples;
	TArray<int32> CellVertices;
	TArray<FIntVector> MixedVertices;
	TArray<int32> VertexRemap;
};
