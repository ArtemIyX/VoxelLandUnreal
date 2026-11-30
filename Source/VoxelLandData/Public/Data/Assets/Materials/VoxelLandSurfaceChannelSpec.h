#pragma once

#include "CoreMinimal.h"
#include "Engine/TextureDefines.h"
#include "VoxelLandSurfaceChannelSpec.generated.h"

USTRUCT()
struct VOXELLANDDATA_API FVoxelLandSurfaceChannelSpec
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FIntPoint Size = FIntPoint::ZeroValue;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TEnumAsByte<TextureMipGenSettings> MipGenSettings = TMGS_NoMipmaps;

	bool operator==(const FVoxelLandSurfaceChannelSpec&) const = default;
};
