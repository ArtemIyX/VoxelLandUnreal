#pragma once

#include "Data/Assets/Materials/VoxelLandSurfaceBakeSpec.h"
#include "Materials/VoxelLandSurfaceCaptureChannels.h"

class UMaterialInterface;

struct FVoxelLandSurfaceBakeValidation
{
	FVoxelLandSurfaceBakeSpec Spec;
	UMaterialInterface* Material = nullptr;
	EVoxelLandSurfaceCaptureChannels Channels = EVoxelLandSurfaceCaptureChannels::None;
	FGuid InputFingerprint;
	int64 EstimatedScratchBytes = 0;
	int64 EstimatedPaletteSourceBytes = 0;
	int64 EstimatedPaletteCookedBytes = 0;
};
