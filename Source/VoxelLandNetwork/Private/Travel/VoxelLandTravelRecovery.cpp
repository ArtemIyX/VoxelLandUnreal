#include "Travel/VoxelLandTravelSubsystem.h"

#include "Configuration/VoxelLandNetworkSettings.h"
#include "Configuration/VoxelLandProjectRecipeResolver.h"
#include "Session/VoxelLandIrisDriverCheck.h"
#include "Session/VoxelLandSessionSubsystem.h"
#include "VoxelLandNetwork.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"

bool UVoxelLandTravelSubsystem::ResetFailedTravel(UWorld& World)
{
	check(IsInGameThread());
	if (!bHasFailedTravelGate || Pending.IsSet() || bIsPreflighting || !IsOwnWorld(World)
		|| GetTickableGameObjectWorld() != &World || !World.HasBegunPlay() || World.bIsTearingDown
		|| HasEngineTravel(World))
	{
		return false;
	}
	if (World.GetNetMode() == NM_Client)
	{
		const FObjectKey WorldKey(&World);
		const FObjectKey DriverKey(World.GetNetDriver());
		FString DriverMessage;
		if (WorldKey == FailedContext.SourceWorld || WorldKey == FailedContext.DestinationWorld
			|| WorldKey == FailedContext.CurrentWorld || DriverKey == FailedContext.SourceDriver
			|| DriverKey == FailedContext.CurrentDriver
			|| FVoxelLandIrisDriverCheck::Probe(World, DriverMessage) != EVoxelLandIrisDriverState::Iris)
		{
			return false;
		}
	}
	FVoxelLandMapBinding Binding;
	FString Error;
	if (FVoxelLandProjectRecipeResolver::CaptureMap(*GetDefault<UVoxelLandNetworkSettings>(), World, Binding, Error)
		!= EVoxelLandAdmissionCode::WaitingForDriver)
	{
		return false;
	}

	UVoxelLandSessionSubsystem* Session = World.GetSubsystem<UVoxelLandSessionSubsystem>();
	if (!Session)
	{
		return false;
	}
	TGuardValue<bool> ResetGuard(bIsPreflighting, true);
	return BeginRecovery(World, *Session, TEXT("Preparing a fresh terrain admission after travel failure."));
}

bool UVoxelLandTravelSubsystem::BeginRecovery(UWorld& World, UVoxelLandSessionSubsystem& Session, FString Reason)
{
	const FObjectKey WorldKey(&World);
	RecoveringWorld = WorldKey;
	bHasFailedTravelGate = false;
	FailedContext = {};
	Session.Activate(World);
	if (RecoveringWorld != WorldKey || World.bIsTearingDown || GetTickableGameObjectWorld() != &World)
	{
		return false;
	}
	const bool bIsClient = World.GetNetMode() == NM_Client;
	if (bIsClient)
	{
		Session.ReplayTravelTransport(World);
		if (RecoveringWorld != WorldKey)
		{
			return false;
		}
	}
	const EVoxelLandAdmissionCode Code = bIsClient ? EVoxelLandAdmissionCode::TravelPreparingDestination
												   : EVoxelLandAdmissionCode::TravelSourceRecovering;
	if (!bIsClient)
	{
		UE_LOG(LogVoxelLandNetwork, Log, TEXT("TravelSourceRecovering map=%s reason=%s"),
			*FVoxelLandProjectRecipeResolver::GetLogicalWorldPackage(World), *Reason);
	}
	SetTravelStatus(Code, MoveTemp(Reason));
	return true;
}

void UVoxelLandTravelSubsystem::NotifyRecoveryStatus(
	const UWorld& World, EVoxelLandAdmissionCode Code, const FString& Message)
{
	const FObjectKey WorldKey(&World);
	if (RecoveringWorld != WorldKey || GetTickableGameObjectWorld() != &World)
	{
		return;
	}
	if (Code == EVoxelLandAdmissionCode::TerrainPrepared)
	{
		RecoveringWorld = FObjectKey();
		const EVoxelLandAdmissionCode Ready = World.GetNetMode() == NM_Client
												? EVoxelLandAdmissionCode::TravelDestinationReady
												: EVoxelLandAdmissionCode::TravelSourceRecovered;
		if (Ready == EVoxelLandAdmissionCode::TravelSourceRecovered)
		{
			UE_LOG(LogVoxelLandNetwork, Log, TEXT("TravelSourceRecovered map=%s"),
				*FVoxelLandProjectRecipeResolver::GetLogicalWorldPackage(World));
		}
		SetTravelStatus(Ready, {});
	}
	else if (uint8(Code) >= uint8(EVoxelLandAdmissionCode::UnsupportedBackend))
	{
		RecoveringWorld = FObjectKey();
		FailedContext.CurrentWorld = WorldKey;
		FailedContext.CurrentDriver = FObjectKey(World.GetNetDriver());
		bHasFailedTravelGate = true;
		UE_LOG(LogVoxelLandNetwork, Warning, TEXT("TravelRecoveryFailed reason=%s"), *Message);
		SetTravelStatus(EVoxelLandAdmissionCode::TravelFailed, Message);
	}
}
