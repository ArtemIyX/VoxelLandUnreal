#pragma once

#include "Data/Assets/Materials/VoxelLandSurfaceChannelSpec.h"
#include "VoxelLandSurfaceBakeSpec.generated.h"

USTRUCT()
struct VOXELLANDDATA_API FVoxelLandSurfaceBakeSpec
{
	GENERATED_BODY()

	static constexpr int32 MaxExtent = 2048;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FVoxelLandSurfaceChannelSpec BaseColor;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FVoxelLandSurfaceChannelSpec Normal;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FVoxelLandSurfaceChannelSpec ORMH;

	bool operator==(const FVoxelLandSurfaceBakeSpec&) const = default;
};
