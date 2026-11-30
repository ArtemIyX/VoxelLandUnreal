#pragma once

#include "CoreMinimal.h"
#include "VoxelLandDescriptorEnvelope.generated.h"

USTRUCT()
struct VOXELLANDNETWORK_API FVoxelLandDescriptorEnvelope
{
	GENERATED_BODY()

	static constexpr int32 MaxBytes = 1024;

	UPROPERTY()
	TArray<uint8> Bytes;

	bool operator==(const FVoxelLandDescriptorEnvelope& Other) const { return Bytes == Other.Bytes; }
};

template <>
struct TStructOpsTypeTraits<FVoxelLandDescriptorEnvelope> : TStructOpsTypeTraitsBase2<FVoxelLandDescriptorEnvelope>
{
	enum
	{
		WithIdenticalViaEquality = true
	};
};
