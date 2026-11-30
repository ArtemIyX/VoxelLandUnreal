#pragma once

#include "Admission/VoxelLandAdmissionStatus.h"
#include "NativeGameplayTags.h"

class FVoxelLandAdmissionDiagnostics final
{
public:
	static FVoxelLandAdmissionStatus Make(
		EVoxelLandAdmissionCode Code, FString Message, const FString& RecipeId, uint32 Detail = 0);

private:
	static FGameplayTag GetTag(EVoxelLandAdmissionCode Code);

	static FNativeGameplayTag Inactive;
	static FNativeGameplayTag WaitingForDriver;
	static FNativeGameplayTag WaitingForDescriptor;
	static FNativeGameplayTag PreparingTerrain;
	static FNativeGameplayTag TerrainPrepared;
	static FNativeGameplayTag WaitingForSpawnFootprint;
	static FNativeGameplayTag SpawnReady;
	static FNativeGameplayTag SpawnActive;
	static FNativeGameplayTag TravelCommitted;
	static FNativeGameplayTag TravelPreparingDestination;
	static FNativeGameplayTag TravelDestinationReady;
	static FNativeGameplayTag TravelSourceRecovering;
	static FNativeGameplayTag TravelSourceRecovered;
	static FNativeGameplayTag UnsupportedBackend;
	static FNativeGameplayTag StartupTimedOut;
	static FNativeGameplayTag InvalidRegistry;
	static FNativeGameplayTag UnknownRecipe;
	static FNativeGameplayTag MissingRecipe;
	static FNativeGameplayTag TerrainRejected;
	static FNativeGameplayTag DuplicateTerrain;
	static FNativeGameplayTag DescriptorRejected;
	static FNativeGameplayTag TransportFailure;
	static FNativeGameplayTag SpawnInvalid;
	static FNativeGameplayTag SpawnCapacity;
	static FNativeGameplayTag TravelRejected;
	static FNativeGameplayTag TravelFailed;
};
