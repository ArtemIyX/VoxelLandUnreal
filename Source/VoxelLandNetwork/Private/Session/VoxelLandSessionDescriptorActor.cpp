#include "Session/VoxelLandSessionDescriptorActor.h"

#include "Session/VoxelLandSessionSubsystem.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

AVoxelLandSessionDescriptorActor::AVoxelLandSessionDescriptorActor()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	bNetLoadOnClient = false;
	bReplicateUsingRegisteredSubObjectList = true;
	SetReplicateMovement(false);
}

void AVoxelLandSessionDescriptorActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AVoxelLandSessionDescriptorActor, Descriptor);
}

bool AVoxelLandSessionDescriptorActor::Publish(FVoxelLandDescriptorEnvelope&& Envelope)
{
	if (!HasAuthority() || Envelope.Bytes.IsEmpty() || Envelope.Bytes.Num() > FVoxelLandDescriptorEnvelope::MaxBytes)
	{
		return false;
	}
	Descriptor = MoveTemp(Envelope);
	ForceNetUpdate();
	return true;
}

void AVoxelLandSessionDescriptorActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (!HasAuthority())
	{
		// The seamless-travel handler carries awake client proxies by default.
		NetDormancy = DORM_DormantAll;
	}
}

void AVoxelLandSessionDescriptorActor::BeginPlay()
{
	Super::BeginPlay();
	OnRep_Descriptor();
}

void AVoxelLandSessionDescriptorActor::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld(); World && World->GetNetMode() == NM_Client)
	{
		if (UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>())
		{
			Session->RetireClientDescriptor(*this);
		}
	}
	Super::EndPlay(Reason);
}

void AVoxelLandSessionDescriptorActor::OnRep_Descriptor()
{
	if (UWorld* World = GetWorld(); World && World->GetNetMode() == NM_Client && !Descriptor.Bytes.IsEmpty())
	{
		if (UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>())
		{
			Session->ReceiveDescriptor(*this, Descriptor);
		}
	}
}
