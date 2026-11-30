#pragma once

#include "CoreMinimal.h"
#include "Data/Graph/Sources/VoxelLandParameterOverride.h"
#include "Data/World/Initialization/VoxelLandDescriptorValidation.h"
#include "Data/World/Initialization/VoxelLandGenerationEvidence.h"
#include "VoxelLandWorldDescriptor.generated.h"

USTRUCT()
struct VOXELLANDDATA_API FVoxelLandWorldDescriptor
{
	GENERATED_BODY()

	static constexpr uint32 CurrentProtocolVersion = 1;
	static constexpr uint32 CurrentGenerationVersion = 1;
	// Version 1 reserves every flag. Assign a named bit only once core applies it.
	static constexpr uint64 SupportedGenerationFlags = 0;
	static constexpr int32 MaxRecipeIdLength = 96;
	static constexpr int32 MaxOverrides = 24;

	UPROPERTY()
	uint32 ProtocolVersion = CurrentProtocolVersion;

	UPROPERTY()
	uint32 GenerationVersion = CurrentGenerationVersion;

	UPROPERTY()
	FGuid WorldInstanceId;

	UPROPERTY()
	uint64 Generation = 0;

	UPROPERTY()
	FString RecipeId;

	UPROPERTY()
	uint64 SeedBits = 0;

	UPROPERTY()
	uint64 GenerationFlags = 0;

	UPROPERTY()
	TArray<FVoxelLandParameterOverride> Overrides;

	// Version 0 is a local/authority preparation request. Network receivers must require evidence.
	UPROPERTY()
	FVoxelLandGenerationEvidence ExpectedEvidence;

	[[nodiscard]] EVoxelLandDescriptorValidation Validate(FString& OutError) const;
	[[nodiscard]] EVoxelLandDescriptorValidation Canonicalize(FString& OutError);
	[[nodiscard]] static bool IsValidRecipeId(FStringView Id);
};
