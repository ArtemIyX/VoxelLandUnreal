#pragma once

#include "CoreMinimal.h"
#include "VoxelLandDescriptorValidation.generated.h"

UENUM()
enum class EVoxelLandDescriptorValidation : uint8
{
	Success = 0,
	UnsupportedProtocol = 1,
	UnsupportedGeneration = 2,
	InvalidWorldIdentity = 3,
	InvalidRecipeId = 4,
	UnsupportedFlags = 5,
	TooManyOverrides = 6,
	InvalidOverride = 7,
	DuplicateOverride = 8,
	InvalidEvidence = 9,
	InvalidRecipe = 10,
	UnsupportedRecipeOverride = 11,
	EvidenceMismatch = 12
};
