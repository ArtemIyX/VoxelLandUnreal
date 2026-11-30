#pragma once

#include "CoreMinimal.h"
#include "VoxelLandRecipeRegistration.generated.h"

class UVoxelLandWorldConfig;

USTRUCT()
struct VOXELLANDNETWORK_API FVoxelLandRecipeRegistration
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "VoxelLand")
	FString RecipeId;

	UPROPERTY(EditAnywhere, Category = "VoxelLand")
	TSoftObjectPtr<UVoxelLandWorldConfig> Config;
};
