#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantCoverageRasterFrame;
struct FVoxelLandMeshData;

class VOXELLANDALGO_API FVoxelLandDistantCoverageRaster final
{
public:
	// Treat even unresolved cross-draw boundaries as uncovered until the next revision.
	[[nodiscard]] static bool Accumulate(const FVoxelLandDistantCoverageRasterFrame& Frame,
		const FVector2D& MeshLogicalOriginCm, const FVoxelLandMeshData& Mesh, TArrayView<uint8> Cells);
	static void Resolve(TArrayView<uint8> Cells);
};
