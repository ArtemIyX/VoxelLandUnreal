#pragma once

#include "CoreMinimal.h"
#include "Travel/VoxelLandTravelMode.h"
#include "UObject/ObjectKey.h"
#include "UObject/SoftObjectPath.h"

struct FVoxelLandTravelRecord
{
	FGuid Id;
	FObjectKey SourceWorld;
	FObjectKey SourceDriver;
	FString DestinationPackage;
	FString RecipeId;
	FSoftObjectPath RecipePath;
	FIntVector StartupChunk = FIntVector::ZeroValue;
	EVoxelLandTravelMode Mode = EVoxelLandTravelMode::Local;
	double Deadline = 0.0;
	bool bIsFollowingAuthority = false;
};
