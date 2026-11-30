#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDescriptorEnvelope;
struct FVoxelLandWorldDescriptor;

class VOXELLANDNETWORK_API FVoxelLandDescriptorCodec final
{
public:
	[[nodiscard]] static bool Encode(
		const FVoxelLandWorldDescriptor& Descriptor, FVoxelLandDescriptorEnvelope& Out, FString& Error);
	[[nodiscard]] static bool Decode(
		const FVoxelLandDescriptorEnvelope& Envelope, FVoxelLandWorldDescriptor& Out, FString& Error);
};
