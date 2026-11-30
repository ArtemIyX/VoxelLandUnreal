#pragma once

#include "CoreMinimal.h"

class FVoxelLandNavigationCancellation final
{
public:
	static constexpr int32 MaxOutstandingJobs = 2;
	static TSharedPtr<FVoxelLandNavigationCancellation, ESPMode::ThreadSafe> TryAcquire();
	static bool HasSlot() { return OutstandingJobs.Load() < MaxOutstandingJobs; }

	FVoxelLandNavigationCancellation() = default;
	~FVoxelLandNavigationCancellation();
	FVoxelLandNavigationCancellation(const FVoxelLandNavigationCancellation&) = delete;
	FVoxelLandNavigationCancellation& operator=(const FVoxelLandNavigationCancellation&) = delete;

	void Cancel() { bIsCancelled.Store(true); }
	bool operator()() const { return bIsCancelled.Load(); }

private:
	static TAtomic<int32> OutstandingJobs;
	TAtomic<bool> bIsCancelled{false};
};
