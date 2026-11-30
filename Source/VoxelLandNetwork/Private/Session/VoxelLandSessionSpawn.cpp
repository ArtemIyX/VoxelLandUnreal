#include "Session/VoxelLandSessionSubsystem.h"

#include "Admission/VoxelLandAdmissionDiagnostics.h"
#include "Session/VoxelLandSpawnSolver.h"
#include "VoxelLandNetwork.h"
#include "World/Collision/VoxelLandCollisionWorldView.h"
#include "World/VoxelLandWorld.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"

bool UVoxelLandSessionSubsystem::RequestSpawn(APlayerController& Controller, const FVoxelLandSpawnProbe& Probe)
{
	const UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || IsTravelBlocked()
		|| !RequiresAdmission() || !IsValid(&Controller) || Controller.GetWorld() != World
		|| Controller.IsActorBeingDestroyed())
	{
		return false;
	}
	if (const FVoxelLandSpawnReservation* Existing = SpawnReservations.Find(&Controller))
	{
		if (Existing->bHasPermit || CanEnterWorld(&Controller))
		{
			return Existing->Probe == Probe;
		}
		if (Existing->Probe == Probe && Existing->Status.Code != EVoxelLandAdmissionCode::SpawnActive)
		{
			return HasPendingSpawn(Controller);
		}
		CancelSpawn(Controller);
		if (SpawnReservations.Contains(&Controller))
		{
			return false;
		}
	}
	if (uint8(AdmissionStatus.Code) >= uint8(EVoxelLandAdmissionCode::UnsupportedBackend))
	{
		return false;
	}
	if (SpawnReservations.Num() >= MaxSpawnReservations)
	{
		RecordAdmissionOutcome(EVoxelLandAdmissionCode::SpawnCapacity);
		return false;
	}

	FVoxelLandSpawnReservation Reservation;
	Reservation.Probe = Probe;
	Reservation.StartupLease = FGuid::NewGuid();
	Reservation.Deadline = bSessionActive ? FPlatformTime::Seconds() + StartupTimeout : 0.0;
	Reservation.Status = FVoxelLandAdmissionDiagnostics::Make(
		EVoxelLandAdmissionCode::WaitingForSpawnFootprint, {}, MapBinding.IsSet() ? MapBinding->RecipeId : FString());
	if (!Probe.IsValid())
	{
		CloseSpawnReservation(Reservation, EVoxelLandAdmissionCode::SpawnInvalid, TEXT("Invalid logical spawn probe."));
	}
	SpawnReservations.Add(&Controller, MoveTemp(Reservation));
	return Probe.IsValid();
}

bool UVoxelLandSessionSubsystem::HasPendingSpawn(const APlayerController& Controller) const
{
	const FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	return !IsTravelBlocked() && Reservation
		&& (Reservation->Deadline == 0.0 || FPlatformTime::Seconds() < Reservation->Deadline)
		&& uint8(AdmissionStatus.Code) < uint8(EVoxelLandAdmissionCode::UnsupportedBackend)
		&& (Reservation->Status.Code == EVoxelLandAdmissionCode::WaitingForSpawnFootprint
			|| Reservation->Status.Code == EVoxelLandAdmissionCode::SpawnReady);
}

FVoxelLandAdmissionStatus UVoxelLandSessionSubsystem::GetSpawnStatus(const APlayerController& Controller) const
{
	if (const FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller))
	{
		if (Reservation->Deadline > 0.0 && FPlatformTime::Seconds() >= Reservation->Deadline
			&& (Reservation->Status.Code == EVoxelLandAdmissionCode::WaitingForSpawnFootprint
				|| Reservation->Status.Code == EVoxelLandAdmissionCode::SpawnReady))
		{
			return FVoxelLandAdmissionDiagnostics::Make(EVoxelLandAdmissionCode::StartupTimedOut,
				TEXT("The VoxelLand spawn reservation exceeded its deadline."),
				MapBinding.IsSet() ? MapBinding->RecipeId : FString());
		}
		return Reservation->Status;
	}
	if (SpawnReservations.Num() >= MaxSpawnReservations)
	{
		return FVoxelLandAdmissionDiagnostics::Make(EVoxelLandAdmissionCode::SpawnCapacity,
			TEXT("The VoxelLand spawn reservation limit was reached."),
			MapBinding.IsSet() ? MapBinding->RecipeId : FString());
	}
	return AdmissionStatus;
}

void UVoxelLandSessionSubsystem::PrepareSpawnFootprint(const APlayerController& Controller)
{
	FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	AVoxelLandWorld* Terrain = TerrainWorld.Get();
	if (!Reservation || Reservation->bHasStartupLease || !HasPendingSpawn(Controller) || !IsValid(Terrain)
		|| AdmissionStatus.Code != EVoxelLandAdmissionCode::TerrainPrepared)
	{
		return;
	}
	TArray<FVoxelLandChunkKey> Keys;
	if (!Terrain->CollectCollisionFootprintKeys(FVoxelLandSpawnSolver::GetLogicalBounds(Reservation->Probe), Keys))
	{
		CloseSpawnReservation(*Reservation, EVoxelLandAdmissionCode::SpawnInvalid,
			TEXT("The logical spawn probe has no supported terrain footprint."));
		return;
	}
	const FGuid Lease = Reservation->StartupLease;
	const bool bHasLease = Terrain->UpdateCollisionDemand(Lease, Keys);
	Reservation = SpawnReservations.Find(&Controller);
	if (!Reservation || Reservation->StartupLease != Lease || TerrainWorld.Get() != Terrain)
	{
		if (bHasLease && IsValid(Terrain))
		{
			Terrain->ReleaseCollisionDemand(Lease);
		}
		return;
	}
	if (!bHasLease)
	{
		CloseSpawnReservation(*Reservation, EVoxelLandAdmissionCode::SpawnCapacity,
			TEXT("The terrain budget refused the spawn footprint."));
		return;
	}
	Reservation->bHasStartupLease = true;
	Reservation->Footprint = MoveTemp(Keys);
}

bool UVoxelLandSessionSubsystem::TryBeginSpawn(APlayerController& Controller, FTransform& OutTransform)
{
	const UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || Controller.GetWorld() != World
		|| Controller.IsActorBeingDestroyed() || IsValid(Controller.GetPawn())
		|| AdmissionStatus.Code != EVoxelLandAdmissionCode::TerrainPrepared || !HasPendingSpawn(Controller))
	{
		return false;
	}
	PrepareSpawnFootprint(Controller);
	FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	AVoxelLandWorld* Terrain = TerrainWorld.Get();
	if (!Reservation || Reservation->bHasPermit || !Reservation->bHasStartupLease || !IsValid(Terrain)
		|| (!Controller.IsLocalController() && !IsRemotePreparationVerified(&Controller)))
	{
		return false;
	}

	FVoxelLandCollisionWorldView View;
	const EVoxelLandCollisionFootprintReadiness Readiness =
		Terrain->CaptureCompleteCollisionView(Reservation->StartupLease, View);
	if (Readiness == EVoxelLandCollisionFootprintReadiness::Pending)
	{
		Reservation->ProvenPose.Reset();
		return false;
	}
	if (Readiness != EVoxelLandCollisionFootprintReadiness::Ready)
	{
		CloseSpawnReservation(*Reservation, EVoxelLandAdmissionCode::SpawnInvalid,
			TEXT("The authority could not complete the spawn footprint."));
		return false;
	}
	if (!Terrain->IsCollisionViewCurrent(View))
	{
		return false;
	}
	// Only the same reservation can reuse its proof while the complete field and coordinate frame are current.
	if (!Reservation->ProvenPose.IsSet() || Reservation->ProofTerrain.Get() != Terrain
		|| Reservation->ProofEpoch != View.GetConfigurationEpoch() || Reservation->ProofOrigin != View.OriginLocation)
	{
		FTransform ProvenPose;
#if WITH_DEV_AUTOMATION_TESTS
		++Reservation->PoseProofSolvesForTests;
#endif
		if (!FVoxelLandSpawnSolver::FindClearSupport(Reservation->Probe, View, ProvenPose))
		{
			CloseSpawnReservation(*Reservation, EVoxelLandAdmissionCode::SpawnInvalid,
				TEXT("The spawn footprint has no valid upward support and capsule clearance."));
			return false;
		}
		Reservation->ProvenPose = ProvenPose;
		Reservation->ProofTerrain = Terrain;
		Reservation->ProofEpoch = View.GetConfigurationEpoch();
		Reservation->ProofOrigin = View.OriginLocation;
	}
	const FTransform SpawnTransform = Reservation->ProvenPose.GetValue();
	const FGuid StartupLease = Reservation->StartupLease;
	const FGuid LiveLease = FGuid::NewGuid();
	const TArray<FVoxelLandChunkKey> Keys = Reservation->Footprint;
	if (!Terrain->UpdateCollisionDemand(LiveLease, Keys))
	{
		return false;
	}

	Reservation = SpawnReservations.Find(&Controller);
	if (!Reservation || Reservation->StartupLease != StartupLease || TerrainWorld.Get() != Terrain || !IsValid(Terrain)
		|| !Terrain->IsCollisionViewCurrent(View) || !HasPendingSpawn(Controller))
	{
		if (IsValid(Terrain))
		{
			Terrain->ReleaseCollisionDemand(LiveLease);
		}
		return false;
	}
	Reservation->LiveLease = LiveLease;
	Reservation->bHasPermit = true;
	Reservation->Status = FVoxelLandAdmissionDiagnostics::Make(
		EVoxelLandAdmissionCode::SpawnReady, {}, MapBinding.IsSet() ? MapBinding->RecipeId : FString());
	OutTransform = SpawnTransform;
	return true;
}

bool UVoxelLandSessionSubsystem::CanFinishSpawn(const APlayerController& Controller) const
{
	const FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	const UWorld* World = GetWorld();
	const AVoxelLandWorld* Terrain = TerrainWorld.Get();
	const APawn* Pawn = Controller.GetPawn();
	constexpr double PawnPlacementToleranceCm = 1.0;
	double IgnoredChunkSize = 0.0;
	uint64 Epoch = 0;
	return Reservation && Reservation->bHasPermit && Reservation->LiveLease.IsValid() && HasPendingSpawn(Controller)
		&& IsValid(World) && !World->bIsTearingDown && Controller.GetWorld() == World
		&& !Controller.IsActorBeingDestroyed() && IsValid(Terrain) && Reservation->ProofTerrain.Get() == Terrain
		&& Reservation->ProvenPose.IsSet() && World->OriginLocation == Reservation->ProofOrigin
		&& (!IsValid(Pawn)
			|| Pawn->GetActorLocation().Equals(Reservation->ProvenPose->GetLocation(), PawnPlacementToleranceCm))
		&& Terrain->GetTerrainPlacementGrid(IgnoredChunkSize, Epoch) && Epoch == Reservation->ProofEpoch
		&& AdmissionStatus.Code == EVoxelLandAdmissionCode::TerrainPrepared
		&& (Controller.IsLocalController() || IsRemotePreparationVerified(&Controller));
}

bool UVoxelLandSessionSubsystem::FinishSpawn(APlayerController& Controller, APawn* SpawnedPawn)
{
	FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	AVoxelLandWorld* Terrain = TerrainWorld.Get();
	if (!Reservation || !Reservation->bHasPermit)
	{
		return false;
	}
	const bool bIsPossessed = IsValid(SpawnedPawn) && !SpawnedPawn->IsActorBeingDestroyed()
						   && SpawnedPawn == Controller.GetPawn() && SpawnedPawn->GetController() == &Controller
						   && SpawnedPawn->GetWorld() == GetWorld();
	if (!bIsPossessed || !CanFinishSpawn(Controller))
	{
		if (IsValid(Terrain))
		{
			Terrain->ReleaseCollisionDemand(Reservation->LiveLease);
		}
		Reservation->LiveLease.Invalidate();
		Reservation->bHasPermit = false;
		Reservation->Status = FVoxelLandAdmissionDiagnostics::Make(EVoxelLandAdmissionCode::WaitingForSpawnFootprint,
			{}, MapBinding.IsSet() ? MapBinding->RecipeId : FString());
		return false;
	}
	Terrain->ReleaseCollisionDemand(Reservation->StartupLease);
	Reservation->ProvenPose.Reset();
	Reservation->ProofTerrain.Reset();
	Reservation->bHasStartupLease = false;
	Reservation->bHasPermit = false;
	Reservation->Pawn = SpawnedPawn;
	Reservation->Status = FVoxelLandAdmissionDiagnostics::Make(
		EVoxelLandAdmissionCode::SpawnActive, {}, MapBinding.IsSet() ? MapBinding->RecipeId : FString());
	UE_LOG(LogVoxelLandNetwork, Log, TEXT("SpawnActivated generation=%llu owner=%s"), AuthorityGeneration,
		*Controller.GetName());
	return true;
}

void UVoxelLandSessionSubsystem::AdvanceSpawnReservations(UWorld& World)
{
	TArray<TWeakObjectPtr<const APlayerController>, TInlineAllocator<MaxSpawnReservations>> Pending;
	TArray<TWeakObjectPtr<const APlayerController>, TInlineAllocator<MaxSpawnReservations>> Active;
	for (FSpawnReservationMap::TIterator It = SpawnReservations.CreateIterator(); It; ++It)
	{
		const APlayerController* Controller = It.Key().Get();
		FVoxelLandSpawnReservation& Reservation = It.Value();
		const bool bHasLostPawn = Reservation.Status.Code == EVoxelLandAdmissionCode::SpawnActive
							   && (!Reservation.Pawn.IsValid() || Reservation.Pawn->IsActorBeingDestroyed()
								   || (Controller && Controller->GetPawn() != Reservation.Pawn.Get()));
		const bool bHasLostConnection =
			!Reservation.OwnerConnection.IsExplicitlyNull()
			&& (!Controller || !Reservation.OwnerConnection.IsValid()
				|| GetLiveRemoteConnection(*Controller, World) != Reservation.OwnerConnection.Get());
		if (!Controller || Controller->IsActorBeingDestroyed() || Controller->GetWorld() != &World || bHasLostPawn
			|| bHasLostConnection)
		{
			ReleaseSpawnLeases(Reservation);
			It.RemoveCurrent();
			continue;
		}
		if (Reservation.Status.Code == EVoxelLandAdmissionCode::SpawnActive)
		{
			Active.Add(Controller);
			continue;
		}
		if (uint8(Reservation.Status.Code) >= uint8(EVoxelLandAdmissionCode::UnsupportedBackend))
		{
			continue;
		}
		if (FPlatformTime::Seconds() >= Reservation.Deadline)
		{
			CloseSpawnReservation(Reservation, EVoxelLandAdmissionCode::StartupTimedOut,
				TEXT("The VoxelLand spawn reservation exceeded its deadline."));
			continue;
		}
		Pending.Add(Controller);
	}
	for (const TWeakObjectPtr<const APlayerController>& Entry : Pending)
	{
		if (const APlayerController* Controller = Entry.Get())
		{
			PrepareSpawnFootprint(*Controller);
		}
	}
	for (const TWeakObjectPtr<const APlayerController>& Entry : Active)
	{
		if (const APlayerController* Controller = Entry.Get())
		{
			UpdatePlayerLiveDemand(*Controller);
		}
	}
	PublishStreamingCounters();
}

void UVoxelLandSessionSubsystem::CancelSpawn(APlayerController& Controller)
{
	FVoxelLandSpawnReservation Retired;
	if (SpawnReservations.RemoveAndCopyValue(&Controller, Retired))
	{
		ReleaseSpawnLeases(Retired);
		RetireAuthorityEndpoint(Controller);
	}
}

void UVoxelLandSessionSubsystem::CloseSpawnReservation(
	FVoxelLandSpawnReservation& Reservation, EVoxelLandAdmissionCode Code, FString Message)
{
	ReleaseSpawnLeases(Reservation);
	RecordAdmissionOutcome(Code);
	Reservation.Status = FVoxelLandAdmissionDiagnostics::Make(
		Code, MoveTemp(Message), MapBinding.IsSet() ? MapBinding->RecipeId : FString());
}

void UVoxelLandSessionSubsystem::ReleaseSpawnLeases(FVoxelLandSpawnReservation& Reservation)
{
	if (AVoxelLandWorld* Terrain = TerrainWorld.Get(); IsValid(Terrain))
	{
		Terrain->ReleaseCollisionDemand(Reservation.StartupLease);
		Terrain->ReleaseCollisionDemand(Reservation.LiveLease);
	}
	Reservation.Footprint.Reset();
	Reservation.ProvenPose.Reset();
	Reservation.ProofTerrain.Reset();
	Reservation.LiveLease.Invalidate();
	Reservation.bHasPermit = false;
	Reservation.bHasStartupLease = false;
}

void UVoxelLandSessionSubsystem::StopSpawnReservations()
{
	for (TPair<TWeakObjectPtr<const APlayerController>, FVoxelLandSpawnReservation>& Entry : SpawnReservations)
	{
		ReleaseSpawnLeases(Entry.Value);
	}
	SpawnReservations.Reset();
	if (AVoxelLandWorld* Terrain = TerrainWorld.Get(); IsValid(Terrain))
	{
		Terrain->ReleaseCollisionDemand(ClientStartupLease);
	}
	ClientStartupLease.Invalidate();
	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() != NM_Client)
	{
		PublishStreamingCounters();
	}
}
