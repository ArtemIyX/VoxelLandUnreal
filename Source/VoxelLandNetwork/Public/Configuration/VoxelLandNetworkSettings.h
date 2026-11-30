#pragma once

#include "CoreMinimal.h"
#include "Configuration/VoxelLandMapBinding.h"
#include "Configuration/VoxelLandRecipeRegistration.h"
#include "Engine/DeveloperSettings.h"
#include "VoxelLandNetworkSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "VoxelLand Networking"))
class VOXELLANDNETWORK_API UVoxelLandNetworkSettings final : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxRecipeCount = 64;
	static constexpr int32 MaxMapCount = 64;
	static constexpr float MinStartupTimeoutSeconds = 1.0f;
	static constexpr float MaxStartupTimeoutSeconds = 120.0f;

	UPROPERTY(Config, EditAnywhere, Category = "VoxelLand")
	TArray<FVoxelLandRecipeRegistration> Recipes;

	UPROPERTY(Config, EditAnywhere, Category = "VoxelLand")
	TArray<FVoxelLandMapBinding> MapBindings;

	UPROPERTY(Config, EditAnywhere, Category = "VoxelLand", meta = (ClampMin = "1", ClampMax = "120", Units = "s"))
	float StartupTimeoutSeconds = 30.0f;
};
