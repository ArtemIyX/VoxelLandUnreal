#pragma once

#include "CoreMinimal.h"
#include "Admission/VoxelLandAdmissionCode.h"
#include "GameplayTagContainer.h"
#include "VoxelLandAdmissionStatus.generated.h"

USTRUCT(BlueprintType)
struct VOXELLANDNETWORK_API FVoxelLandAdmissionStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "VoxelLand")
	EVoxelLandAdmissionCode Code = EVoxelLandAdmissionCode::Inactive;

	UPROPERTY(BlueprintReadOnly, Category = "VoxelLand")
	FGameplayTag Tag;

	UPROPERTY(BlueprintReadOnly, Category = "VoxelLand")
	FString Message;

	UPROPERTY()
	uint64 Fingerprint = 0;
};
