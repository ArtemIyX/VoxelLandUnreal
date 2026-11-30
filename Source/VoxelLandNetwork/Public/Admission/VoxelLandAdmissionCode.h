#pragma once

#include "CoreMinimal.h"
#include "VoxelLandAdmissionCode.generated.h"

UENUM(BlueprintType)
enum class EVoxelLandAdmissionCode : uint8
{
	Inactive = 0,
	WaitingForDriver = 1,
	WaitingForDescriptor = 2,
	PreparingTerrain = 3,
	TerrainPrepared = 4,
	WaitingForSpawnFootprint = 5,
	SpawnReady = 6,
	SpawnActive = 7,
	TravelCommitted = 8,
	TravelPreparingDestination = 9,
	TravelDestinationReady = 10,
	TravelSourceRecovering = 11,
	TravelSourceRecovered = 12,
	UnsupportedBackend = 32,
	StartupTimedOut = 33,
	InvalidRegistry = 34,
	UnknownRecipe = 35,
	MissingRecipe = 36,
	TerrainRejected = 37,
	DuplicateTerrain = 38,
	DescriptorRejected = 39,
	TransportFailure = 40,
	SpawnInvalid = 41,
	SpawnCapacity = 42,
	TravelRejected = 43,
	TravelFailed = 44
};
