#include "Session/VoxelLandSessionSubsystem.h"

#include "VoxelLandNetwork.h"
#include "World/VoxelLandWorld.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

TRACE_DECLARE_INT_COUNTER(VoxelSessionActivePlayers, TEXT("VoxelLand/Network/ActivePlayers"));
TRACE_DECLARE_INT_COUNTER(VoxelSessionPendingPlayers, TEXT("VoxelLand/Network/PendingPlayers"));
TRACE_DECLARE_INT_COUNTER(VoxelSessionStartupLeases, TEXT("VoxelLand/Network/StartupLeases"));
TRACE_DECLARE_INT_COUNTER(VoxelSessionLiveLeases, TEXT("VoxelLand/Network/LiveLeases"));
TRACE_DECLARE_INT_COUNTER(VoxelSessionRetargetRefusals, TEXT("VoxelLand/Network/RetargetRefusals"));
TRACE_DECLARE_INT_COUNTER(VoxelSessionRetargetRetries, TEXT("VoxelLand/Network/RetargetRetries"));
TRACE_DECLARE_INT_COUNTER(VoxelSessionSpawnCapacityRejections, TEXT("VoxelLand/Network/SpawnCapacityRejections"));
TRACE_DECLARE_INT_COUNTER(VoxelSessionJoinTimeouts, TEXT("VoxelLand/Network/JoinTimeouts"));

void UVoxelLandSessionSubsystem::UpdatePlayerLiveDemand(const APlayerController& Controller)
{
	FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	AVoxelLandWorld* Terrain = TerrainWorld.Get();
	if (IsTravelBlocked() || !Reservation || Reservation->Status.Code != EVoxelLandAdmissionCode::SpawnActive
		|| !Reservation->LiveLease.IsValid() || !IsValid(Terrain) || !Reservation->Pawn.IsValid()
		|| Reservation->Pawn.Get() != Controller.GetPawn())
	{
		return;
	}

	FIntVector Center;
	if (!Terrain->TryGetLogicalChunk(Reservation->Pawn->GetActorLocation(), Center)
		|| (Reservation->LiveDemandCenter.IsSet() && Reservation->LiveDemandCenter.GetValue() == Center))
	{
		return;
	}
	// Retry admission if capacity becomes available without rebuilding denied keys every frame.
	const double Now = FPlatformTime::Seconds();
	const bool bIsRepeatedCenter =
		Reservation->LastAttemptedLiveCenter.IsSet() && Reservation->LastAttemptedLiveCenter.GetValue() == Center;
	if (bIsRepeatedCenter && Now < Reservation->NextLiveDemandRetry)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_UpdatePlayerLiveDemand);
	TArray<FVoxelLandChunkKey> Keys;
	const FGuid LiveLease = Reservation->LiveLease;
	const bool bHasNewDemand =
		Terrain->CollectCollisionBubbleKeys(Center, Keys) && Terrain->UpdateCollisionDemand(LiveLease, Keys);
	Reservation = SpawnReservations.Find(&Controller);
	if (!Reservation || Reservation->LiveLease != LiveLease || TerrainWorld.Get() != Terrain || IsTravelBlocked())
	{
		if (bHasNewDemand && IsValid(Terrain))
		{
			Terrain->ReleaseCollisionDemand(LiveLease);
		}
		return;
	}
	if (bIsRepeatedCenter)
	{
		++RetargetRetries;
		TRACE_COUNTER_SET(VoxelSessionRetargetRetries, RetargetRetries);
	}
	if (!bHasNewDemand)
	{
		++RetargetRefusals;
		TRACE_COUNTER_SET(VoxelSessionRetargetRefusals, RetargetRefusals);
		constexpr double RetryDelaySeconds = 0.5;
		Reservation->LastAttemptedLiveCenter = Center;
		Reservation->NextLiveDemandRetry = Now + RetryDelaySeconds;
		if (!bIsRepeatedCenter)
		{
			UE_LOG(LogVoxelLandNetwork, Log, TEXT("LiveDemandRetained owner=%s logical=(%d,%d,%d)"),
				*Controller.GetName(), Center.X, Center.Y, Center.Z);
		}
		return;
	}
	Reservation->LiveDemandCenter = Center;
	Reservation->LiveDemandKeyCount = Keys.Num();
	Reservation->LastAttemptedLiveCenter.Reset();
	UE_LOG(LogVoxelLandNetwork, Log, TEXT("LiveDemandMoved owner=%s logical=(%d,%d,%d) keys=%d"), *Controller.GetName(),
		Center.X, Center.Y, Center.Z, Keys.Num());
}

bool UVoxelLandSessionSubsystem::GetPlayerLiveDemand(
	const APlayerController& Controller, FIntVector& OutCenter, int32& OutKeys) const
{
	check(IsInGameThread());
	const FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	if (!Reservation || !Reservation->LiveDemandCenter.IsSet() || !CanEnterWorld(&Controller))
	{
		return false;
	}
	OutCenter = Reservation->LiveDemandCenter.GetValue();
	OutKeys = Reservation->LiveDemandKeyCount;
	return true;
}

bool UVoxelLandSessionSubsystem::GetStreamingStats(FVoxelLandSessionStreamingStats& Out) const
{
	check(IsInGameThread());
	const AVoxelLandWorld* Terrain = TerrainWorld.Get();
	FVoxelLandSessionStreamingStats Stats;
	Stats.bHasTerrain = IsValid(Terrain) && Terrain->GetFieldStreamingStats(Stats);
	if (!Stats.bHasTerrain && !RequiresAdmission())
	{
		return false;
	}
	Stats.RetargetRefusals = RetargetRefusals;
	Stats.RetargetRetries = RetargetRetries;
	Stats.SpawnCapacityRejections = SpawnCapacityRejections;
	Stats.JoinTimeouts = JoinTimeouts;
	CollectPlayerStreamingStats(Stats);
	Out = Stats;
	return true;
}

void UVoxelLandSessionSubsystem::CollectPlayerStreamingStats(FVoxelLandSessionStreamingStats& Stats) const
{
	Stats.StartupLeases += ClientStartupLease.IsValid();
	for (const TPair<TWeakObjectPtr<const APlayerController>, FVoxelLandSpawnReservation>& Entry : SpawnReservations)
	{
		const APlayerController* Controller = Entry.Key.Get();
		const FVoxelLandSpawnReservation& Reservation = Entry.Value;
		Stats.ActivePlayers += Controller && Reservation.Status.Code == EVoxelLandAdmissionCode::SpawnActive
							&& Reservation.Pawn.IsValid() && Reservation.Pawn.Get() == Controller->GetPawn();
		Stats.PendingPlayers += Controller && HasPendingSpawn(*Controller);
		Stats.StartupLeases += Reservation.bHasStartupLease;
		Stats.LiveLeases += Reservation.LiveLease.IsValid();
	}
}

void UVoxelLandSessionSubsystem::RecordAdmissionOutcome(EVoxelLandAdmissionCode Code)
{
	if (Code == EVoxelLandAdmissionCode::SpawnCapacity)
	{
		++SpawnCapacityRejections;
		TRACE_COUNTER_SET(VoxelSessionSpawnCapacityRejections, SpawnCapacityRejections);
	}
	else if (Code == EVoxelLandAdmissionCode::StartupTimedOut)
	{
		++JoinTimeouts;
		TRACE_COUNTER_SET(VoxelSessionJoinTimeouts, JoinTimeouts);
	}
}

void UVoxelLandSessionSubsystem::PublishStreamingCounters() const
{
	FVoxelLandSessionStreamingStats Stats;
	CollectPlayerStreamingStats(Stats);
	TRACE_COUNTER_SET(VoxelSessionActivePlayers, Stats.ActivePlayers);
	TRACE_COUNTER_SET(VoxelSessionPendingPlayers, Stats.PendingPlayers);
	TRACE_COUNTER_SET(VoxelSessionStartupLeases, Stats.StartupLeases);
	TRACE_COUNTER_SET(VoxelSessionLiveLeases, Stats.LiveLeases);
}
