#pragma once

#include "Data/World/Streaming/VoxelLandFieldStreamingStats.h"

struct FVoxelLandSessionStreamingStats : FVoxelLandFieldStreamingStats
{
	int32 ActivePlayers = 0;
	int32 PendingPlayers = 0;
	int32 StartupLeases = 0;
	int32 LiveLeases = 0;
	int64 RetargetRefusals = 0;
	int64 RetargetRetries = 0;
	int64 SpawnCapacityRejections = 0;
	int64 JoinTimeouts = 0;
	bool bHasTerrain = false;
};
