#pragma once

#include "CoreMinimal.h"

class UVoxelLandSurfaceMaterial;
struct FVoxelLandSurfaceBakeValidation;
struct FVoxelLandSurfaceCaptureOutput;

class FVoxelLandSurfacePixelPacking final
{
public:
	[[nodiscard]] static bool Pack(const UVoxelLandSurfaceMaterial& Surface,
		const FVoxelLandSurfaceBakeValidation& Input, FVoxelLandSurfaceCaptureOutput& Images, TArray<FColor>& ORMH,
		TFunctionRef<bool()> IsCancelled, FText& Error);
	[[nodiscard]] static bool ValidateHeight(const UVoxelLandSurfaceMaterial& Surface, FText& Error);
};
