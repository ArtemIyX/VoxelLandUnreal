#include "World/VoxelLandWorld.h"

#include "Data/World/Streaming/VoxelLandWorldState.h"
#include "VoxelLandNavigationRuntime.h"
#include "Engine/World.h"
#include "HAL/PlatformProcess.h"

FVoxelLandNavigationTileResult AVoxelLandWorld::UpdateNavigationDemand(
	const FGuid& ConsumerId, TConstArrayView<FVoxelLandNavigationTileRequest> Requests, TArray<uint64>& OutContentKeys)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	check(IsInGameThread());
	if (!ConsumerId.IsValid())
	{
		return {EStatus::Failed, TEXT("Navigation demand requires a valid consumer identifier."), {}};
	}
	if (Requests.IsEmpty())
	{
		ReleaseNavigationDemand(ConsumerId);
		OutContentKeys.Reset();
		return {EStatus::Ready, {}, {}};
	}
	const UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown || bLifecycleEnded || IsActorBeingDestroyed())
	{
		return {EStatus::Stale, TEXT("The navigation source world is retiring."), {}};
	}
	if (bIsEditorTerrainPreview)
	{
		return {EStatus::Failed, TEXT("Navigation requires a gameplay terrain world."), {}};
	}
	if (!State)
	{
		return {EStatus::Pending, TEXT("The terrain generation is not ready for navigation demand."), {}};
	}
	if (!State->GenerationEvidence.IsSet())
	{
		return {EStatus::Failed, TEXT("The terrain generation has no canonical identity for navigation."), {}};
	}
	if (!FPlatformProcess::SupportsMultithreading())
	{
		return {EStatus::Failed, TEXT("Navigation extraction requires worker threads."), {}};
	}
	if (!Navigation)
	{
		Navigation = MakeUnique<FVoxelLandNavigationRuntime>();
	}
	return Navigation->Update(*this, ConsumerId, Requests, OutContentKeys);
}

void AVoxelLandWorld::ReleaseNavigationDemand(const FGuid& ConsumerId)
{
	check(IsInGameThread());
	if (Navigation)
	{
		Navigation->Release(*this, ConsumerId);
	}
}

FVoxelLandNavigationTileResult AVoxelLandWorld::GetNavigationTile(
	uint64 ContentKey, TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe>& Out) const
{
	check(IsInGameThread());
	return Navigation ? Navigation->GetTile(ContentKey, Out)
					  : FVoxelLandNavigationTileResult{EVoxelLandNavigationTileStatus::Stale, {}, {}};
}

FVoxelLandNavigationDemandStats AVoxelLandWorld::GetNavigationStats() const
{
	check(IsInGameThread());
	return Navigation ? Navigation->GetStats() : FVoxelLandNavigationDemandStats();
}
