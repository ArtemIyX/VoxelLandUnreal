#pragma once

#include "CoreMinimal.h"

class IVoxelLandSurfaceCaptureBackend;
class UVoxelLandSurfaceMaterial;
struct FVoxelLandSurfaceBakeValidation;

class VOXELLANDEDITOR_API FVoxelLandSurfaceMaterialBaker final
{
public:
	[[nodiscard]] static bool Validate(
		const UVoxelLandSurfaceMaterial& Surface, FVoxelLandSurfaceBakeValidation& Out, FText& Error);
	[[nodiscard]] static bool Bake(UVoxelLandSurfaceMaterial& Surface, FText& Error);
	[[nodiscard]] static bool Bake(UVoxelLandSurfaceMaterial& Surface, FText& Error, TFunctionRef<bool()> IsCancelled,
		IVoxelLandSurfaceCaptureBackend* CaptureOverride = nullptr);
};
