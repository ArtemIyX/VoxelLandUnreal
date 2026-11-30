#pragma once

#include "CoreMinimal.h"
#include "Admission/VoxelLandAdmissionCode.h"
#include "Configuration/VoxelLandMapBinding.h"
#include "Configuration/VoxelLandRecipeRegistration.h"

class UWorld;
class UVoxelLandNetworkSettings;

class FVoxelLandProjectRecipeResolver final
{
public:
	static bool IsBoundMap(const UVoxelLandNetworkSettings& Settings, const UWorld& World);
	static EVoxelLandAdmissionCode CaptureMap(const UVoxelLandNetworkSettings& Settings, const UWorld& World,
		FVoxelLandMapBinding& OutBinding, FString& OutError);
	static EVoxelLandAdmissionCode CaptureMapPackage(const UVoxelLandNetworkSettings& Settings,
		const FString& WorldPackage, FVoxelLandMapBinding& OutBinding, FString& OutError);
	static FString GetLogicalWorldPackage(const UWorld& World);
	static EVoxelLandAdmissionCode ResolveRecipe(const UVoxelLandNetworkSettings& Settings, const FString& RecipeId,
		FVoxelLandRecipeRegistration& OutRecipe, FString& OutError);

private:
	static bool IsTransitionPackage(const FString& WorldPackage);
	static FString GetMapPackage(const FVoxelLandMapBinding& Binding);
	static EVoxelLandAdmissionCode ValidateRegistry(const UVoxelLandNetworkSettings& Settings, FString& OutError);
};
