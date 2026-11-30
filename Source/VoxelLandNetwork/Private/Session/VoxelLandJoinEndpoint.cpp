#include "Session/VoxelLandJoinEndpoint.h"

#include "Session/VoxelLandSessionSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

AVoxelLandJoinEndpoint::AVoxelLandJoinEndpoint()
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	bNetLoadOnClient = false;
	bReplicateUsingRegisteredSubObjectList = true;
	SetReplicateMovement(false);
}

void AVoxelLandJoinEndpoint::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AVoxelLandJoinEndpoint, Ticket, COND_OwnerOnly);
}

bool AVoxelLandJoinEndpoint::AssignTicket(const FVoxelLandSpawnTicket& InTicket)
{
	if (!HasAuthority() || !IsValid(Cast<APlayerController>(GetOwner())) || !InTicket.IsValid())
	{
		return false;
	}
	Ticket = InTicket;
	ForceNetUpdate();
	return true;
}

void AVoxelLandJoinEndpoint::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (!HasAuthority())
	{
		// The seamless-travel handler carries awake client proxies by default.
		NetDormancy = DORM_DormantAll;
	}
}

void AVoxelLandJoinEndpoint::BeginPlay()
{
	Super::BeginPlay();
	OnRep_Ticket();
}

void AVoxelLandJoinEndpoint::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld(); World && World->GetNetMode() == NM_Client)
	{
		if (UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>())
		{
			Session->RetireClientEndpoint(*this);
		}
	}
	Super::EndPlay(Reason);
}

void AVoxelLandJoinEndpoint::OnRep_Ticket()
{
	if (UWorld* World = GetWorld(); World && World->GetNetMode() == NM_Client && Ticket.IsValid())
	{
		if (UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>())
		{
			Session->ReceiveTicket(*this, Ticket);
		}
	}
}

void AVoxelLandJoinEndpoint::ServerAcknowledgePreparation_Implementation(
	const FVoxelLandSpawnTicket& Receipt, const FVoxelLandGenerationEvidence& Evidence)
{
	if (UWorld* World = GetWorld())
	{
		if (UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>())
		{
			Session->AcceptPreparation(*this, Receipt, Evidence);
		}
	}
}
