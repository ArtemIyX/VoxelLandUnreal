#pragma once

#include "Admission/VoxelLandAdmissionStatus.h"
#include "CoreMinimal.h"
#include "Data/Field/Chunks/VoxelLandChunkKey.h"
#include "Protocol/VoxelLandSpawnProbe.h"

class APawn;
class AVoxelLandWorld;
class UNetConnection;

struct FVoxelLandSpawnReservation
{
	FVoxelLandSpawnProbe Probe;
	TArray<FVoxelLandChunkKey> Footprint;
	FVoxelLandAdmissionStatus Status;
	FGuid StartupLease;
	FGuid LiveLease;
	TWeakObjectPtr<APawn> Pawn;
	TWeakObjectPtr<UNetConnection> OwnerConnection;
	TOptional<FIntVector> LiveDemandCenter;
	TOptional<FIntVector> LastAttemptedLiveCenter;
	int32 LiveDemandKeyCount = 0;
	double NextLiveDemandRetry = 0.0;
	double Deadline = 0.0;
	TOptional<FTransform> ProvenPose;
	TWeakObjectPtr<const AVoxelLandWorld> ProofTerrain;
	uint64 ProofEpoch = 0;
	FIntVector ProofOrigin = FIntVector::ZeroValue;
#if WITH_DEV_AUTOMATION_TESTS
	int32 PoseProofSolvesForTests = 0;
#endif
	bool bHasStartupLease = false;
	bool bHasPermit = false;
};
