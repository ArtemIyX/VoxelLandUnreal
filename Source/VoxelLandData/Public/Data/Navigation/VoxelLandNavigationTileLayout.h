#pragma once

#include "Data/Navigation/VoxelLandNavigationTileRequest.h"

struct FVoxelLandNavigationTileLayout
{
	static constexpr uint32 ExporterVersion = 1;
	static constexpr int32 QuantizationUnitsPerCell = 4096;

	FVoxelLandNavigationTileRequest Request;
	// Unclipped tile extent for backend grid spacing and tile addressing.
	FVoxelLandNavigationLatticeBounds NominalCoreBounds;
	// Core and padded bounds are half-open bounds of primal edge origins.
	FVoxelLandNavigationLatticeBounds CoreBounds;
	FVoxelLandNavigationLatticeBounds PaddedBounds;
	// Inclusive, including transverse support cells required to form seam faces.
	FVoxelLandNavigationLatticeBounds SampleBounds;
	// Inclusive canonical base-cell lookups for SampleBounds.
	FVoxelLandNavigationLatticeBounds RequiredCellBounds;
	TOptional<FVoxelLandNavigationLatticeBounds> AlignedDomain;
	FInt64Vector OriginLattice = FInt64Vector::ZeroValue;
	FIntVector SampleDimensions = FIntVector::ZeroValue;
	double BaseVoxelSizeCm = 0.0;
	int32 SampleStride = 0;
	uint64 ContentKey = 0;

	[[nodiscard]] FVector3d GetLogicalOriginCm() const { return FVector3d(OriginLattice) * BaseVoxelSizeCm; }
};
