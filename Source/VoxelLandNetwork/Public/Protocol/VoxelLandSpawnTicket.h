#pragma once

#include "CoreMinimal.h"
#include "Protocol/VoxelLandSpawnProbe.h"
#include "VoxelLandSpawnTicket.generated.h"

struct FVoxelLandWorldDescriptor;

USTRUCT()
struct VOXELLANDNETWORK_API FVoxelLandSpawnTicket
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid TicketId;

	UPROPERTY()
	FGuid WorldInstanceId;

	UPROPERTY()
	uint64 Generation = 0;

	UPROPERTY()
	FIntVector StartupChunk = FIntVector::ZeroValue;

	UPROPERTY()
	uint64 Revision = 1;

	UPROPERTY()
	FVoxelLandSpawnProbe Probe;

	bool IsValid() const;
	bool Matches(const FVoxelLandWorldDescriptor& Descriptor) const;
	bool operator==(const FVoxelLandSpawnTicket& Other) const = default;
};
