#pragma once

#include "CoreMinimal.h"
#include "VoxelLandMapBinding.generated.h"

class UWorld;

USTRUCT()
struct VOXELLANDNETWORK_API FVoxelLandMapBinding
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "VoxelLand")
	TSoftObjectPtr<UWorld> Map;

	UPROPERTY(EditAnywhere, Category = "VoxelLand")
	FString RecipeId;

	UPROPERTY(EditAnywhere, Category = "VoxelLand")
	FIntVector StartupChunk = FIntVector::ZeroValue;

	// Visual settings do not participate in generation identity.
	UPROPERTY(EditAnywhere, Category = "VoxelLand")
	bool bEnableHeightClipmap = false;
};
