#pragma once

#include "CoreMinimal.h"
#include "Data/Assets/Materials/VoxelLandMaterialPaletteLimits.h"
#include "Data/Meshing/VoxelLandResolvedMaterialRule.h"

class FVoxelLandMaterialGraphProgram;
class IVoxelLandMaterialSignalSource;

struct FVoxelLandMaterialAppearance
{
	static constexpr uint8 MaxSlots = FVoxelLandMaterialPaletteLimits::MaxSlots;
	static constexpr uint8 FallbackSlot = 0;

	TArray<FVoxelLandResolvedMaterialRule> Rules;
	TArray<FLinearColor> DistantMacroColors;
	uint8 SlotCount = 1;
	uint64 Seed = 0;
	float TerrainAmbientOcclusionStrength = 0.0f;
	TSharedPtr<const FVoxelLandMaterialGraphProgram, ESPMode::ThreadSafe> Program;
	TSharedPtr<const IVoxelLandMaterialSignalSource, ESPMode::ThreadSafe> Signals;
};
