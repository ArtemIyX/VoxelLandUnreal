#include "Session/VoxelLandSessionSubsystem.h"

#include "Protocol/VoxelLandDescriptorCodec.h"
#include "Session/VoxelLandJoinEndpoint.h"
#include "Session/VoxelLandSessionDescriptorActor.h"
#include "VoxelLandIrisDriverCheck.h"
#include "VoxelLandNetwork.h"
#include "World/VoxelLandWorld.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"

bool UVoxelLandSessionSubsystem::RestartAuthorityGeneration()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || IsTravelBlocked()
		|| AdmissionStatus.Code != EVoxelLandAdmissionCode::TerrainPrepared || AuthorityGeneration == MAX_uint64)
	{
		return false;
	}
	StopSession();
	if (bSessionActive || GetWorld() != World || !IsValid(World) || World->bIsTearingDown)
	{
		return false;
	}
	Activate(*World);
	return bSessionActive;
}

bool UVoxelLandSessionSubsystem::PublishAuthorityDescriptor(UWorld& World, const FVoxelLandWorldDescriptor& Descriptor)
{
	FString Error;
	FVoxelLandDescriptorEnvelope Envelope;
	if (!FVoxelLandDescriptorCodec::Encode(Descriptor, Envelope, Error))
	{
		SetStatus(EVoxelLandAdmissionCode::DescriptorRejected, MoveTemp(Error));
		return false;
	}
	const uint64 Serial = ActivationSerial;
	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVoxelLandSessionDescriptorActor* Actor = World.SpawnActor<AVoxelLandSessionDescriptorActor>(Params);
	if (!IsCurrent(Serial))
	{
		if (IsValid(Actor) && !World.bIsTearingDown)
		{
			Actor->Destroy();
		}
		return false;
	}
	if (!IsValid(Actor) || !Actor->Publish(MoveTemp(Envelope)))
	{
		if (IsValid(Actor))
		{
			Actor->Destroy();
		}
		if (IsCurrent(Serial))
		{
			SetStatus(EVoxelLandAdmissionCode::TransportFailure, TEXT("Could not publish the VoxelLand descriptor."));
		}
		return false;
	}
	DescriptorActor = Actor;
	NextEndpointScan = 0.0;
	UE_LOG(LogVoxelLandNetwork, Log, TEXT("DescriptorPublished world=%s generation=%llu recipe=%s evidence=%016llx"),
		*Descriptor.WorldInstanceId.ToString(), Descriptor.Generation, *Descriptor.RecipeId,
		Descriptor.ExpectedEvidence.GenerationFingerprint);
	return true;
}

UNetConnection* UVoxelLandSessionSubsystem::GetLiveRemoteConnection(
	const APlayerController& Controller, const UWorld& World)
{
	if (!IsValid(&Controller) || Controller.GetWorld() != &World || Controller.IsLocalController()
		|| Controller.IsActorBeingDestroyed())
	{
		return nullptr;
	}
	UNetConnection* Connection = Controller.GetNetConnection();
	return IsValid(Connection) && Connection->GetDriver() == World.GetNetDriver()
				&& Connection->GetConnectionState() == USOCK_Open
			 ? Connection
			 : nullptr;
}

void UVoxelLandSessionSubsystem::AdvanceAuthorityTransport(UWorld& World)
{
	constexpr double ScanIntervalSeconds = 0.25;
	constexpr int32 MaxRemotePlayers = 4;
	const double Time = FPlatformTime::Seconds();
	if (Time < NextEndpointScan)
	{
		return;
	}
	NextEndpointScan = Time + ScanIntervalSeconds;
	const TOptional<FVoxelLandWorldDescriptor> Descriptor = GetPreparedDescriptor();
	FString DriverError;
	if (!Descriptor.IsSet() || !DescriptorActor.IsValid()
		|| FVoxelLandIrisDriverCheck::Probe(World, DriverError) != EVoxelLandIrisDriverState::Iris)
	{
		const uint64 Serial = ActivationSerial;
		StopTransport();
		if (bSessionActive && ActivationSerial == Serial)
		{
			StopTerrain();
		}
		if (bSessionActive && ActivationSerial == Serial)
		{
			SetStatus(EVoxelLandAdmissionCode::TransportFailure, TEXT("The active VoxelLand Iris session was lost."));
		}
		return;
	}

	TArray<TWeakObjectPtr<AVoxelLandJoinEndpoint>, TInlineAllocator<MaxRemotePlayers>> Retired;
	for (auto It = AuthorityEndpoints.CreateIterator(); It; ++It)
	{
		APlayerController* Controller = It.Key().Get();
		AVoxelLandJoinEndpoint* Endpoint = It.Value().Get();
		UNetConnection* Connection = Controller ? GetLiveRemoteConnection(*Controller, World) : nullptr;
		const TWeakObjectPtr<UNetConnection>* OwnerConnection = EndpointConnections.Find(It.Value());
		const FVoxelLandSpawnReservation* Reservation = Controller ? SpawnReservations.Find(Controller) : nullptr;
		if (!Connection || !Endpoint || Endpoint->GetOwner() != Controller || !OwnerConnection || !Reservation
			|| uint8(Reservation->Status.Code) >= uint8(EVoxelLandAdmissionCode::UnsupportedBackend)
			|| OwnerConnection->Get() != Connection || !Endpoint->GetTicket().Matches(Descriptor.GetValue()))
		{
			Retired.Add(It.Value());
			EndpointConnections.Remove(It.Value());
			VerifiedEndpoints.Remove(It.Value());
			It.RemoveCurrent();
		}
	}
	const uint64 Serial = ActivationSerial;
	for (const TWeakObjectPtr<AVoxelLandJoinEndpoint>& Entry : Retired)
	{
		if (AVoxelLandJoinEndpoint* Endpoint = Entry.Get())
		{
			Endpoint->Destroy();
		}
	}
	if (!bSessionActive || ActivationSerial != Serial || World.bIsTearingDown)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator();
		It && AuthorityEndpoints.Num() < MaxRemotePlayers; ++It)
	{
		APlayerController* Controller = It->Get();
		if (Controller && HasPendingSpawn(*Controller) && !AuthorityEndpoints.Contains(Controller)
			&& GetLiveRemoteConnection(*Controller, World))
		{
			IssueRemoteTicket(World, *Controller, Descriptor.GetValue());
			if (!bSessionActive || ActivationSerial != Serial || World.bIsTearingDown)
			{
				return;
			}
		}
	}
}

void UVoxelLandSessionSubsystem::IssueRemoteTicket(
	UWorld& World, APlayerController& Controller, const FVoxelLandWorldDescriptor& Descriptor)
{
	FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(&Controller);
	if (!MapBinding.IsSet() || !Reservation || !HasPendingSpawn(Controller) || AuthorityTicketRevision == MAX_uint64)
	{
		return;
	}
	const FGuid ReservationId = Reservation->StartupLease;
	UNetConnection* Connection = GetLiveRemoteConnection(Controller, World);
	if (!Connection)
	{
		return;
	}
	const uint64 Serial = ActivationSerial;
	FVoxelLandSpawnTicket Ticket;
	Ticket.TicketId = FGuid::NewGuid();
	Ticket.WorldInstanceId = Descriptor.WorldInstanceId;
	Ticket.Generation = Descriptor.Generation;
	Ticket.StartupChunk = MapBinding->StartupChunk;
	Ticket.Revision = ++AuthorityTicketRevision;
	Ticket.Probe = Reservation->Probe;
	const FTransform Transform = FTransform::Identity;
	AVoxelLandJoinEndpoint* Endpoint =
		World.SpawnActorDeferred<AVoxelLandJoinEndpoint>(AVoxelLandJoinEndpoint::StaticClass(), Transform, &Controller,
			nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!IsValid(Endpoint))
	{
		return;
	}
	if (!bSessionActive || ActivationSerial != Serial || !Endpoint->AssignTicket(Ticket))
	{
		Endpoint->Destroy();
		return;
	}
	Endpoint->FinishSpawning(Transform);
	Reservation = SpawnReservations.Find(&Controller);
	if (!bSessionActive || ActivationSerial != Serial || !IsValid(Endpoint) || !Reservation
		|| Reservation->StartupLease != ReservationId || GetLiveRemoteConnection(Controller, World) != Connection)
	{
		if (IsValid(Endpoint) && !World.bIsTearingDown)
		{
			Endpoint->Destroy();
		}
		return;
	}
	Reservation->OwnerConnection = Connection;
	AuthorityEndpoints.Add(&Controller, Endpoint);
	EndpointConnections.Add(Endpoint, Connection);
	UE_LOG(LogVoxelLandNetwork, Log, TEXT("JoinTicketIssued world=%s generation=%llu ticket=%s owner=%s"),
		*Ticket.WorldInstanceId.ToString(), Ticket.Generation, *Ticket.TicketId.ToString(), *Controller.GetName());
}

bool UVoxelLandSessionSubsystem::IsRemotePreparationVerified(const APlayerController* Controller) const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World) || !IsValid(Controller) || Controller->GetWorld() != World
		|| Controller->IsActorBeingDestroyed() || Controller->IsLocalController())
	{
		return false;
	}
	const UNetConnection* LiveConnection = Controller->GetNetConnection();
	const TWeakObjectPtr<AVoxelLandJoinEndpoint>* Endpoint =
		AuthorityEndpoints.Find(TWeakObjectPtr<APlayerController>(const_cast<APlayerController*>(Controller)));
	const TWeakObjectPtr<UNetConnection>* RecordedConnection = Endpoint ? EndpointConnections.Find(*Endpoint) : nullptr;
	return IsValid(LiveConnection) && LiveConnection->GetDriver() == World->GetNetDriver()
		&& LiveConnection->GetConnectionState() == USOCK_Open && RecordedConnection
		&& RecordedConnection->Get() == LiveConnection && Endpoint->IsValid() && VerifiedEndpoints.Contains(*Endpoint);
}

void UVoxelLandSessionSubsystem::AcceptPreparation(
	AVoxelLandJoinEndpoint& Source, const FVoxelLandSpawnTicket& Ticket, const FVoxelLandGenerationEvidence& Evidence)
{
	UWorld* World = GetWorld();
	APlayerController* Controller = Cast<APlayerController>(Source.GetOwner());
	if (!bUsesIris || !IsValid(World) || World->GetNetMode() == NM_Client || Source.GetWorld() != World
		|| !IsValid(Controller) || !HasPendingSpawn(*Controller) || VerifiedEndpoints.Contains(&Source))
	{
		return;
	}
	const TWeakObjectPtr<AVoxelLandJoinEndpoint>* Current = AuthorityEndpoints.Find(Controller);
	UNetConnection* Connection = GetLiveRemoteConnection(*Controller, *World);
	const TWeakObjectPtr<UNetConnection>* RecordedConnection = EndpointConnections.Find(&Source);
	const TOptional<FVoxelLandWorldDescriptor> Descriptor = GetPreparedDescriptor();
	const FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(Controller);
	if (!Current || Current->Get() != &Source || !Connection || !RecordedConnection || !Reservation
		|| Reservation->OwnerConnection.Get() != Connection || !(Reservation->Probe == Ticket.Probe)
		|| RecordedConnection->Get() != Connection || !Descriptor.IsSet() || !(Ticket == Source.GetTicket())
		|| !Ticket.Matches(Descriptor.GetValue()) || !(Evidence == Descriptor->ExpectedEvidence))
	{
		return;
	}
	VerifiedEndpoints.Add(&Source);
	UE_LOG(LogVoxelLandNetwork, Log,
		TEXT("PreparationVerified world=%s generation=%llu ticket=%s owner=%s evidence=%016llx"),
		*Ticket.WorldInstanceId.ToString(), Ticket.Generation, *Ticket.TicketId.ToString(), *Controller->GetName(),
		Evidence.GenerationFingerprint);
}

bool UVoxelLandSessionSubsystem::IsClientTransportSource(const AActor& Source, bool bMayRetrySpawn) const
{
	const UWorld* World = GetWorld();
	return IsValid(World) && !World->bIsTearingDown && World->GetNetMode() == NM_Client && IsValid(&Source)
		&& !Source.IsActorBeingDestroyed() && Source.GetWorld() == World && RequiresAdmission()
		&& (bMayRetrySpawn || uint8(AdmissionStatus.Code) < uint8(EVoxelLandAdmissionCode::UnsupportedBackend));
}

void UVoxelLandSessionSubsystem::ReceiveDescriptor(
	AVoxelLandSessionDescriptorActor& Source, const FVoxelLandDescriptorEnvelope& Envelope)
{
	if (!IsClientTransportSource(Source))
	{
		return;
	}
	FVoxelLandWorldDescriptor Candidate;
	FString Error;
	if (!FVoxelLandDescriptorCodec::Decode(Envelope, Candidate, Error))
	{
		StopTerrain();
		SetStatus(EVoxelLandAdmissionCode::DescriptorRejected, MoveTemp(Error));
		return;
	}
	if (SeenClientWorldInstanceId.IsValid()
		&& (Candidate.WorldInstanceId != SeenClientWorldInstanceId || Candidate.Generation < SeenClientGeneration))
	{
		return;
	}
	if (Candidate.Generation == SeenClientGeneration)
	{
		if (!(ClientEnvelope == Envelope))
		{
			StopTerrain();
			SetStatus(EVoxelLandAdmissionCode::DescriptorRejected,
				TEXT("Conflicting descriptor for the active VoxelLand generation."));
			return;
		}
		const AVoxelLandSessionDescriptorActor* Active = DescriptorActor.Get();
		if (!Active || Active->IsActorBeingDestroyed())
		{
			DescriptorActor = &Source;
			ClientDescriptorReplacement.Reset();
		}
		else if (Active != &Source)
		{
			// Keep the latest equivalent replacement during replication and EndPlay overlap.
			ClientDescriptorReplacement = &Source;
		}
		return;
	}
	SeenClientWorldInstanceId = Candidate.WorldInstanceId;
	SeenClientGeneration = Candidate.Generation;
	ClientDescriptorReplacement.Reset();
	DescriptorActor = &Source;
	ClientEnvelope = Envelope;
	ClientDescriptor = MoveTemp(Candidate);
	if (ClientTicket.IsSet()
		&& (ClientTicket->WorldInstanceId != ClientDescriptor->WorldInstanceId
			|| ClientTicket->Generation < ClientDescriptor->Generation))
	{
		ClientTicket.Reset();
		ClientEndpoint.Reset();
	}
	ResetClientPreparation();
}

void UVoxelLandSessionSubsystem::ReceiveTicket(AVoxelLandJoinEndpoint& Source, const FVoxelLandSpawnTicket& Ticket)
{
	const bool bIsSpawnRetry = bUsesIris && LastClientTicket.IsSet()
							&& (AdmissionStatus.Code == EVoxelLandAdmissionCode::SpawnInvalid
								|| AdmissionStatus.Code == EVoxelLandAdmissionCode::SpawnCapacity)
							&& Ticket.WorldInstanceId == LastClientTicket->WorldInstanceId
							&& Ticket.Generation == LastClientTicket->Generation
							&& Ticket.Revision > LastClientTicket->Revision;
	if (!IsClientTransportSource(Source, bIsSpawnRetry) || !Ticket.IsValid())
	{
		return;
	}
	if (Source.GetOwner() && !Source.GetOwner()->IsA<APlayerController>())
	{
		return;
	}
	if ((SeenClientWorldInstanceId.IsValid()
			&& (Ticket.WorldInstanceId != SeenClientWorldInstanceId || Ticket.Generation < SeenClientGeneration))
		|| (ClientTicket.IsSet() && Ticket.WorldInstanceId == ClientTicket->WorldInstanceId
			&& Ticket.Generation < ClientTicket->Generation))
	{
		return;
	}
	if (LastClientTicket.IsSet() && LastClientTicket->WorldInstanceId == Ticket.WorldInstanceId)
	{
		const bool bIsOldRevision =
			LastClientTicket->Generation == Ticket.Generation
			&& (Ticket.Revision < LastClientTicket->Revision
				|| (Ticket.Revision == LastClientTicket->Revision && !(Ticket == LastClientTicket.GetValue())));
		if (Ticket.Generation < LastClientTicket->Generation || bIsOldRevision)
		{
			return;
		}
	}
	if (ClientEndpoint.IsValid() && ClientTicket.IsSet() && Ticket == ClientTicket.GetValue())
	{
		return;
	}
	const bool bIsSameGeneration = ClientTicket.IsSet() && ClientTicket->WorldInstanceId == Ticket.WorldInstanceId
								&& ClientTicket->Generation == Ticket.Generation;
	ClientEndpoint = &Source;
	ClientTicket = Ticket;
	LastClientTicket = Ticket;
	if (bIsSpawnRetry)
	{
		StartupDeadline = FPlatformTime::Seconds() + StartupTimeout;
		SetStatus(EVoxelLandAdmissionCode::WaitingForDescriptor);
		return;
	}
	if (bIsSameGeneration && IsValid(TerrainWorld.Get()))
	{
		TerrainWorld->ReleaseCollisionDemand(ClientStartupLease);
		ClientStartupLease.Invalidate();
		if (AdmissionStatus.Code == EVoxelLandAdmissionCode::WaitingForSpawnFootprint
			|| AdmissionStatus.Code == EVoxelLandAdmissionCode::TerrainPrepared)
		{
			StartupDeadline = FPlatformTime::Seconds() + StartupTimeout;
			SetStatus(EVoxelLandAdmissionCode::WaitingForSpawnFootprint);
		}
		return;
	}
	ResetClientPreparation();
}

void UVoxelLandSessionSubsystem::ResetClientPreparation()
{
	if (AdmissionStatus.Code != EVoxelLandAdmissionCode::PreparingTerrain
		&& AdmissionStatus.Code != EVoxelLandAdmissionCode::WaitingForSpawnFootprint
		&& AdmissionStatus.Code != EVoxelLandAdmissionCode::TerrainPrepared)
	{
		return;
	}
	const uint64 Serial = ++ActivationSerial;
	StopTerrain();
	if (bSessionActive && ActivationSerial == Serial)
	{
		StartupDeadline = FPlatformTime::Seconds() + StartupTimeout;
		SetStatus(EVoxelLandAdmissionCode::WaitingForDescriptor);
	}
}

void UVoxelLandSessionSubsystem::RetireClientDescriptor(const AVoxelLandSessionDescriptorActor& Source)
{
	const AVoxelLandSessionDescriptorActor* Replacement = ClientDescriptorReplacement.Get();
	if (!Replacement || Replacement == &Source || Replacement->IsActorBeingDestroyed())
	{
		ClientDescriptorReplacement.Reset();
	}
	if (DescriptorActor.Get(true) != &Source)
	{
		return;
	}
	DescriptorActor = ClientDescriptorReplacement;
	ClientDescriptorReplacement.Reset();
	if (!DescriptorActor.IsValid())
	{
		// Retain canonical identity so a replacement cannot change this generation's payload.
		ResetClientPreparation();
	}
}

void UVoxelLandSessionSubsystem::RetireAuthorityEndpoint(const APlayerController& Controller)
{
	TWeakObjectPtr<AVoxelLandJoinEndpoint> Entry;
	if (!AuthorityEndpoints.RemoveAndCopyValue(const_cast<APlayerController*>(&Controller), Entry))
	{
		return;
	}
	EndpointConnections.Remove(Entry);
	VerifiedEndpoints.Remove(Entry);
	if (AVoxelLandJoinEndpoint* Endpoint = Entry.Get())
	{
		Endpoint->Destroy();
	}
}

void UVoxelLandSessionSubsystem::ReplayTravelTransport(UWorld& World)
{
	// RepNotify may already have run while admission was closed on this fresh connection.
	for (TActorIterator<AVoxelLandSessionDescriptorActor> It(&World); It; ++It)
	{
		if (!It->HasAuthority())
		{
			It->OnRep_Descriptor();
		}
	}
	for (TActorIterator<AVoxelLandJoinEndpoint> It(&World); It; ++It)
	{
		if (!It->HasAuthority())
		{
			It->OnRep_Ticket();
		}
	}
}

void UVoxelLandSessionSubsystem::RetireClientEndpoint(const AVoxelLandJoinEndpoint& Source)
{
	if (ClientEndpoint.Get(true) == &Source)
	{
		ClientEndpoint.Reset();
		ClientTicket.Reset();
		ResetClientPreparation();
	}
}

void UVoxelLandSessionSubsystem::StopTransport()
{
	const TWeakObjectPtr<AVoxelLandSessionDescriptorActor> Retired = DescriptorActor;
	DescriptorActor.Reset();
	ClientDescriptorReplacement.Reset();
	ClientEnvelope.Bytes.Reset();
	ClientDescriptor.Reset();
	ClientTicket.Reset();
	LastClientTicket.Reset();
	ClientEndpoint.Reset();
	EndpointConnections.Reset();
	VerifiedEndpoints.Reset();
	NextEndpointScan = 0.0;
	bUsesIris = false;

	TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<AVoxelLandJoinEndpoint>> Endpoints =
		MoveTemp(AuthorityEndpoints);
	AuthorityEndpoints.Reset();
	const UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client)
	{
		return;
	}
	for (const TPair<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<AVoxelLandJoinEndpoint>>& Entry : Endpoints)
	{
		if (AVoxelLandJoinEndpoint* Endpoint = Entry.Value.Get())
		{
			Endpoint->Destroy();
		}
	}
	if (AVoxelLandSessionDescriptorActor* Actor = Retired.Get())
	{
		Actor->Destroy();
	}
}
