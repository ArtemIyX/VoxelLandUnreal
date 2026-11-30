#pragma once

#include "Data/Assets/Materials/VoxelLandSurfaceHeightMode.h"
#include "VoxelLandSurfaceMaterialRecipe.generated.h"

class UMaterialInterface;
class UTexture2D;
class UVoxelLandMaterialPalette;

USTRUCT()
struct VOXELLANDDATA_API FVoxelLandSurfaceMaterialRecipe
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Source",
		meta = (AllowedClasses = "/Script/Engine.Material,/Script/Engine.MaterialInstanceConstant"))
	TSoftObjectPtr<UMaterialInterface> SourceMaterial;

	UPROPERTY(EditAnywhere, Category = "Source",
		meta = (ToolTip =
					"Inherit channel sizes and source mip settings from this palette's fallback surface. The fallback surface defines its own resolution."))
	TSoftObjectPtr<UVoxelLandMaterialPalette> TargetPalette;

	UPROPERTY(EditAnywhere, Category = "Source",
		meta = (ToolTip = "Starting resolution for a surface that defines its own channel sizes."))
	FIntPoint Resolution = FIntPoint(512, 512);

	UPROPERTY(EditAnywhere, Category = "Blend Height")
	EVoxelLandSurfaceHeightMode HeightMode = EVoxelLandSurfaceHeightMode::Constant;

	UPROPERTY(EditAnywhere, Category = "Blend Height",
		meta = (EditCondition = "HeightMode == EVoxelLandSurfaceHeightMode::Constant", EditConditionHides,
			ClampMin = "0.0", ClampMax = "1.0"))
	float ConstantHeight = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Blend Height",
		meta = (EditCondition = "HeightMode == EVoxelLandSurfaceHeightMode::Texture", EditConditionHides,
			ToolTip = "Bake the linear red channel with wrapping bilinear filtering over one normalized UV tile."))
	TSoftObjectPtr<UTexture2D> HeightTexture;
};
