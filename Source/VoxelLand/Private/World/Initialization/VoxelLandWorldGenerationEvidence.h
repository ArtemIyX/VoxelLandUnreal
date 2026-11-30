#pragma once

#include "CoreMinimal.h"
#include "Data/World/Initialization/VoxelLandGenerationEvidence.h"

class FVoxelLandGenerator;
struct FVoxelLandM4WorldSnapshot;

class FVoxelLandWorldGenerationEvidence final
{
public:
	static FVoxelLandGenerationEvidence CaptureDirect(const FVoxelLandGenerator& Generator);
	static FVoxelLandGenerationEvidence CaptureHeight(
		const FVoxelLandM4WorldSnapshot& Snapshot, const FVoxelLandGenerator& Generator);

private:
	static uint64 CaptureFingerprint(
		const FVoxelLandGenerationEvidence& Evidence, const FVoxelLandGenerator& Generator);
};
