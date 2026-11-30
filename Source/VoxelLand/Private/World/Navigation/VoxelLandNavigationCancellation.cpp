#include "VoxelLandNavigationCancellation.h"

TAtomic<int32> FVoxelLandNavigationCancellation::OutstandingJobs{0};

TSharedPtr<FVoxelLandNavigationCancellation, ESPMode::ThreadSafe> FVoxelLandNavigationCancellation::TryAcquire()
{
	int32 InUse = OutstandingJobs.Load();
	while (InUse < MaxOutstandingJobs)
	{
		if (OutstandingJobs.CompareExchange(InUse, InUse + 1))
		{
			return MakeShared<FVoxelLandNavigationCancellation, ESPMode::ThreadSafe>();
		}
	}
	return nullptr;
}

FVoxelLandNavigationCancellation::~FVoxelLandNavigationCancellation()
{
	--OutstandingJobs;
}
