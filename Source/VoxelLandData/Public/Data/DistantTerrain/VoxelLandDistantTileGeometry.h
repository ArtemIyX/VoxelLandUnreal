#pragma once

#include "Data/DistantTerrain/VoxelLandDistantHeightEncoding.h"
#include "Data/DistantTerrain/VoxelLandDistantTileRequest.h"
#include "Data/DistantTerrain/VoxelLandDistantTileRimSample.h"

struct FVoxelLandDistantTileGeometry
{
	using FPtr = TSharedPtr<const FVoxelLandDistantTileGeometry, ESPMode::ThreadSafe>;
	static constexpr uint32 CurrentVersion = 1;
	static constexpr int32 HaloWidth = 1;

	uint32 Version = CurrentVersion;
	FVoxelLandDistantTileRequest Request;
	FInt64Point NominalOriginCm = FInt64Point::ZeroValue;
	int64 SpacingCm = 0;
	FVoxelLandDistantHeightEncoding Encoding;
	// Core lies between indices 1 and Num()-2 inclusive, with exact finite boundary endpoints.
	// A finite halo repeats the edge coordinate when the exterior is outside the height domain.
	TArray<int64> AxisX;
	TArray<int64> AxisY;
	TArray<int32> HeightsQ8;
	TArray<uint16> EncodedHeights;
	TArray<FVector3f> Normals;
	// A coarse cell lists its actual interior finer-lattice point, if one exists.
	// To stitch, split that boundary segment at the point instead of interpolating height.
	TArray<FVoxelLandDistantTileRimSample> Rim;
	// Encloses original and decoded vertices. Renderer adds its own displacement/inset margin.
	double MinHeightCm = 0.0;
	double MaxHeightCm = 0.0;

	int32 GetCoreWidth() const { return AxisX.Num() - 2 * HaloWidth; }
	int32 GetCoreHeight() const { return AxisY.Num() - 2 * HaloWidth; }
	int32 GetPageIndex(int32 X, int32 Y) const { return X + AxisX.Num() * Y; }
	int32 GetCoreIndex(int32 X, int32 Y) const { return GetPageIndex(X + HaloWidth, Y + HaloWidth); }
};
