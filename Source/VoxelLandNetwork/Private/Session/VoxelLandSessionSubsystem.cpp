#include "Session/VoxelLandSessionSubsystem.h"

#include "Admission/VoxelLandAdmissionDiagnostics.h"
#include "Configuration/VoxelLandNetworkSettings.h"
#include "Configuration/VoxelLandProjectRecipeResolver.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Session/VoxelLandJoinEndpoint.h"
#include "Travel/VoxelLandTravelSubsystem.h"
#include "VoxelLandIrisDriverCheck.h"
#include "VoxelLandNetwork.h"
#include "World/VoxelLandWorld.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "UObject/StrongObjectPtr.h"

bool UVoxelLandSessionSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelLandSessionSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	Activate(InWorld);
}

void UVoxelLandSessionSubsystem::OnWorldEndPlay(UWorld& InWorld)
{
	StopSession();
	Super::OnWorldEndPlay(InWorld);
}

void UVoxelLandSessionSubsystem::Deinitialize()
{
	StopSession();
	AdmissionChanged.Clear();
	Super::Deinitialize();
}

UVoxelLandTravelSubsystem* UVoxelLandSessionSubsystem::GetTravelCoordinator() const
{
	const UWorld* World = GetWorld();
	const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	return Instance ? Instance->GetSubsystem<UVoxelLandTravelSubsystem>() : nullptr;
}

bool UVoxelLandSessionSubsystem::IsTravelBlocked() const
{
	const UWorld* World = GetWorld();
	const UVoxelLandTravelSubsystem* Travel = GetTravelCoordinator();
	return World && Travel && Travel->IsSpawnBlocked(*World);
}

bool UVoxelLandSessionSubsystem::RequiresAdmission() const
{
	const UWorld* World = GetWorld();
	return bSessionActive || IsTravelBlocked()
		|| (IsValid(World) && DoesSupportWorldType(World->WorldType)
			&& FVoxelLandProjectRecipeResolver::IsBoundMap(*GetDefault<UVoxelLandNetworkSettings>(), *World));
}

bool UVoxelLandSessionSubsystem::CanEnterWorld(const APlayerController* Controller) const
{
	if (!IsValid(Controller) || Controller->GetWorld() != GetWorld() || IsTravelBlocked())
	{
		return false;
	}
	if (!RequiresAdmission())
	{
		return true;
	}
	const FVoxelLandSpawnReservation* Reservation = SpawnReservations.Find(Controller);
	return AdmissionStatus.Code == EVoxelLandAdmissionCode::TerrainPrepared && Reservation
		&& Reservation->Status.Code == EVoxelLandAdmissionCode::SpawnActive && Reservation->Pawn.IsValid()
		&& !Reservation->Pawn->IsActorBeingDestroyed() && Controller->GetPawn() == Reservation->Pawn.Get()
		&& (Controller->IsLocalController() || IsRemotePreparationVerified(Controller));
}

bool UVoxelLandSessionSubsystem::RetryPreparation()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || !World->HasBegunPlay() || World->bIsTearingDown || IsTravelBlocked() || !RequiresAdmission()
		|| uint8(AdmissionStatus.Code) < uint8(EVoxelLandAdmissionCode::UnsupportedBackend))
	{
		return false;
	}
	if (World->GetNetMode() == NM_Client)
	{
		const uint64 Serial = ++ActivationSerial;
		StopTerrain();
		if (!bSessionActive || ActivationSerial != Serial || World->bIsTearingDown)
		{
			return false;
		}
		bUsesIris = false;
		StartupDeadline = FPlatformTime::Seconds() + StartupTimeout;
		SetStatus(EVoxelLandAdmissionCode::WaitingForDriver);
		return bSessionActive;
	}
	StopSession();
	if (bSessionActive || GetWorld() != World || !IsValid(World) || World->bIsTearingDown)
	{
		return false;
	}
	Activate(*World);
	return bSessionActive;
}

TOptional<FVoxelLandWorldDescriptor> UVoxelLandSessionSubsystem::GetPreparedDescriptor() const
{
	return !IsTravelBlocked() && AdmissionStatus.Code == EVoxelLandAdmissionCode::TerrainPrepared
				&& IsValid(TerrainWorld.Get())
			 ? TerrainWorld->GetAppliedWorldDescriptor()
			 : TOptional<FVoxelLandWorldDescriptor>();
}

bool UVoxelLandSessionSubsystem::IsTickable() const
{
	if (!bSessionActive)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	if (AdmissionStatus.Code == EVoxelLandAdmissionCode::TerrainPrepared)
	{
		return World && World->GetNetMode() != NM_Client && (bUsesIris || !SpawnReservations.IsEmpty());
	}
	return AdmissionStatus.Code == EVoxelLandAdmissionCode::WaitingForDriver
		|| AdmissionStatus.Code == EVoxelLandAdmissionCode::WaitingForDescriptor
		|| AdmissionStatus.Code == EVoxelLandAdmissionCode::PreparingTerrain
		|| AdmissionStatus.Code == EVoxelLandAdmissionCode::WaitingForSpawnFootprint;
}

TStatId UVoxelLandSessionSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelLandSessionSubsystem, STATGROUP_Tickables);
}

void UVoxelLandSessionSubsystem::Activate(UWorld& World)
{
	if (IsTravelBlocked())
	{
		return;
	}
	const UVoxelLandNetworkSettings& Settings = *GetDefault<UVoxelLandNetworkSettings>();
	FVoxelLandMapBinding Binding;
	FString Problem;
	const EVoxelLandAdmissionCode Code = FVoxelLandProjectRecipeResolver::CaptureMap(Settings, World, Binding, Problem);
	if (Code == EVoxelLandAdmissionCode::Inactive)
	{
		return;
	}
	++ActivationSerial;
	bSessionActive = true;
	if (Code != EVoxelLandAdmissionCode::WaitingForDriver)
	{
		SetStatus(Code, MoveTemp(Problem));
		return;
	}
	const uint64 Serial = ActivationSerial;
	if (UVoxelLandTravelSubsystem* Travel = GetTravelCoordinator();
		Travel && (!Travel->ClaimDestination(World, Binding) || !bSessionActive || ActivationSerial != Serial))
	{
		return;
	}
	MapBinding = MoveTemp(Binding);
	if (AdmissionStatus.Code == EVoxelLandAdmissionCode::DescriptorRejected)
	{
		return;
	}
	const float Timeout =
		FMath::IsFinite(Settings.StartupTimeoutSeconds)
			? FMath::Clamp(Settings.StartupTimeoutSeconds, UVoxelLandNetworkSettings::MinStartupTimeoutSeconds,
				  UVoxelLandNetworkSettings::MaxStartupTimeoutSeconds)
			: UVoxelLandNetworkSettings::MaxStartupTimeoutSeconds;
	StartupTimeout = Timeout;
	StartupDeadline = FPlatformTime::Seconds() + StartupTimeout;
	for (TPair<TWeakObjectPtr<const APlayerController>, FVoxelLandSpawnReservation>& Entry : SpawnReservations)
	{
		if (Entry.Value.Deadline == 0.0)
		{
			Entry.Value.Deadline = StartupDeadline;
		}
	}
	SetStatus(EVoxelLandAdmissionCode::WaitingForDriver);
}

void UVoxelLandSessionSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || !IsTickable())
	{
		return;
	}
	if (AdmissionStatus.Code == EVoxelLandAdmissionCode::TerrainPrepared)
	{
		const uint64 Serial = ActivationSerial;
		AdvanceSpawnReservations(*World);
		if (bSessionActive && ActivationSerial == Serial && bUsesIris)
		{
			AdvanceAuthorityTransport(*World);
		}
		return;
	}
	if (FPlatformTime::Seconds() >= StartupDeadline)
	{
		const uint64 Serial = ActivationSerial;
		StopTerrain();
		if (bSessionActive && ActivationSerial == Serial)
		{
			SetStatus(
				EVoxelLandAdmissionCode::StartupTimedOut, TEXT("VoxelLand session startup exceeded its deadline."));
		}
		return;
	}
	if (AdmissionStatus.Code == EVoxelLandAdmissionCode::WaitingForDriver)
	{
		AdvanceDriver(*World);
	}
	else if (AdmissionStatus.Code == EVoxelLandAdmissionCode::WaitingForDescriptor)
	{
		StartClient(*World);
	}
	else if (AdmissionStatus.Code == EVoxelLandAdmissionCode::WaitingForSpawnFootprint)
	{
		AdvanceClientSpawnReadiness();
	}
}

void UVoxelLandSessionSubsystem::AdvanceDriver(UWorld& World)
{
	FString Message;
	const EVoxelLandIrisDriverState Driver = FVoxelLandIrisDriverCheck::Probe(World, Message);
	if (Driver == EVoxelLandIrisDriverState::Waiting)
	{
		return;
	}
	if (Driver == EVoxelLandIrisDriverState::Unsupported)
	{
		if (!bWarnedUnsupportedBackend)
		{
			bWarnedUnsupportedBackend = true;
			UE_LOG(LogVoxelLandNetwork, Warning, TEXT("%s"), *Message);
		}
		SetStatus(EVoxelLandAdmissionCode::UnsupportedBackend, MoveTemp(Message));
		return;
	}
	bUsesIris = Driver == EVoxelLandIrisDriverState::Iris;
	if (World.GetNetMode() == NM_Client)
	{
		SetStatus(EVoxelLandAdmissionCode::WaitingForDescriptor);
		return;
	}
	StartAuthority(World);
}

void UVoxelLandSessionSubsystem::StartAuthority(UWorld& World)
{
	if (MapBinding.IsSet() && World.HasBegunPlay())
	{
		PrepareTerrain(World, MapBinding->RecipeId, MapBinding->StartupChunk, nullptr);
	}
}

void UVoxelLandSessionSubsystem::StartClient(UWorld& World)
{
	if (!bUsesIris || World.GetNetMode() != NM_Client || !ClientDescriptor.IsSet() || !ClientTicket.IsSet()
		|| !ClientTicket->Matches(ClientDescriptor.GetValue()) || !DescriptorActor.IsValid()
		|| !ClientEndpoint.IsValid())
	{
		return;
	}
	const APlayerController* Owner = Cast<APlayerController>(ClientEndpoint->GetOwner());
	if (!IsValid(Owner) || !Owner->IsLocalController() || Owner->GetWorld() != &World)
	{
		return;
	}
	PrepareTerrain(World, ClientDescriptor->RecipeId, ClientTicket->StartupChunk, &ClientDescriptor.GetValue());
}

void UVoxelLandSessionSubsystem::PrepareTerrain(
	UWorld& World, const FString& RecipeId, FIntVector StartupChunk, const FVoxelLandWorldDescriptor* RemoteDescriptor)
{
	const bool bClientPreparation = RemoteDescriptor != nullptr;
	FVoxelLandWorldDescriptor Descriptor = bClientPreparation ? *RemoteDescriptor : FVoxelLandWorldDescriptor();
	FVoxelLandRecipeRegistration Entry;
	FString Problem;
	const EVoxelLandAdmissionCode Code = FVoxelLandProjectRecipeResolver::ResolveRecipe(
		*GetDefault<UVoxelLandNetworkSettings>(), RecipeId, Entry, Problem);
	if (Code != EVoxelLandAdmissionCode::PreparingTerrain)
	{
		SetStatus(Code, MoveTemp(Problem));
		return;
	}
	const uint64 Serial = ActivationSerial;
	SetStatus(EVoxelLandAdmissionCode::PreparingTerrain);
	if (!IsCurrent(Serial))
	{
		return;
	}
	const TStrongObjectPtr<UVoxelLandWorldConfig> Recipe(Entry.Config.LoadSynchronous());
	if (!IsCurrent(Serial))
	{
		return;
	}
	if (!Recipe.IsValid())
	{
		SetStatus(EVoxelLandAdmissionCode::MissingRecipe,
			FString::Printf(TEXT("Could not load cooked VoxelLand recipe '%s'."), *Entry.RecipeId));
		return;
	}
	if (!bClientPreparation)
	{
		if (!AuthorityWorldInstanceId.IsValid())
		{
			AuthorityWorldInstanceId = FGuid::NewGuid();
		}
		UVoxelLandTravelSubsystem* Travel = GetTravelCoordinator();
		if ((Travel && !Travel->AllocateGeneration(World, AuthorityGeneration))
			|| (!Travel && AuthorityGeneration == MAX_uint64))
		{
			SetStatus(EVoxelLandAdmissionCode::TerrainRejected,
				TEXT("Could not allocate the next VoxelLand session generation."));
			return;
		}
		if (!Travel)
		{
			++AuthorityGeneration;
		}
		Descriptor.WorldInstanceId = AuthorityWorldInstanceId;
		Descriptor.Generation = AuthorityGeneration;
		Descriptor.RecipeId = Entry.RecipeId;
		Descriptor.SeedBits = uint64(Recipe->Seed);
		if (Recipe->IsDirectDensity())
		{
			Descriptor.Overrides = Recipe->Overrides;
		}
	}
	if (TActorIterator<AVoxelLandWorld> Existing(&World); Existing)
	{
		SetStatus(EVoxelLandAdmissionCode::DuplicateTerrain,
			TEXT("A bound VoxelLand map already contains a terrain world. Let the session create its own terrain."));
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVoxelLandWorld* Spawned = World.SpawnActor<AVoxelLandWorld>(Params);
	if (!IsCurrent(Serial))
	{
		if (IsValid(Spawned) && !World.bIsTearingDown)
		{
			Spawned->Destroy();
		}
		return;
	}
	if (!IsValid(Spawned))
	{
		SetStatus(EVoxelLandAdmissionCode::TerrainRejected, TEXT("Could not create the VoxelLand terrain world."));
		return;
	}
	TerrainWorld = Spawned;
	Spawned->bDataOnly = World.GetNetMode() == NM_DedicatedServer;
	Spawned->bEnableM7Clipmap = !Spawned->bDataOnly && !Recipe->IsDirectDensity() && MapBinding->bEnableHeightClipmap;
	Spawned->OnInitializationFinished.AddDynamic(this, &UVoxelLandSessionSubsystem::HandleInitializationFinished);
	if (bClientPreparation)
	{
		UE_LOG(LogVoxelLandNetwork, Log, TEXT("RemotePreparationStarted world=%s generation=%llu ticket=%s recipe=%s"),
			*Descriptor.WorldInstanceId.ToString(), Descriptor.Generation, *ClientTicket->TicketId.ToString(),
			*Descriptor.RecipeId);
	}
	if (!Spawned->InitializeFromDescriptor(Recipe.Get(), Descriptor, StartupChunk) && IsCurrent(Serial))
	{
		HandleInitializationFinished(false);
	}
}

void UVoxelLandSessionSubsystem::HandleInitializationFinished(bool bSuccess)
{
	if (!bSessionActive || AdmissionStatus.Code != EVoxelLandAdmissionCode::PreparingTerrain
		|| !IsValid(TerrainWorld.Get()))
	{
		return;
	}
	const bool bTimedOut = FPlatformTime::Seconds() >= StartupDeadline;
	const TOptional<FVoxelLandWorldDescriptor> Descriptor = TerrainWorld->GetAppliedWorldDescriptor();
	UWorld* World = GetWorld();
	if (!bTimedOut && bSuccess && Descriptor.IsSet() && IsValid(World))
	{
		if (bUsesIris && World->GetNetMode() == NM_Client)
		{
			if (!ClientTicket.IsSet() || !ClientTicket->Matches(Descriptor.GetValue()) || !ClientEndpoint.IsValid())
			{
				ResetClientPreparation();
				return;
			}
			SetStatus(EVoxelLandAdmissionCode::WaitingForSpawnFootprint);
			return;
		}
		else if (bUsesIris)
		{
			const uint64 Serial = ActivationSerial;
			if (!PublishAuthorityDescriptor(*World, Descriptor.GetValue()))
			{
				if (bSessionActive && ActivationSerial == Serial)
				{
					StopTerrain();
				}
				return;
			}
		}
		SetStatus(EVoxelLandAdmissionCode::TerrainPrepared);
		return;
	}
	FString Message = TerrainWorld->LastInitializationError;
	const EVoxelLandDescriptorValidation Validation = TerrainWorld->GetLastDescriptorValidation();
	if (!bTimedOut && Validation == EVoxelLandDescriptorValidation::EvidenceMismatch && ClientTicket.IsSet())
	{
		UE_LOG(LogVoxelLandNetwork, Log, TEXT("RemoteEvidenceRejected world=%s generation=%llu ticket=%s reason=%s"),
			*ClientTicket->WorldInstanceId.ToString(), ClientTicket->Generation, *ClientTicket->TicketId.ToString(),
			*Message);
	}
	const uint32 Detail = uint32(Validation);
	const uint64 Serial = ActivationSerial;
	StopTerrain();
	if (bSessionActive && ActivationSerial == Serial)
	{
		if (bTimedOut)
		{
			SetStatus(
				EVoxelLandAdmissionCode::StartupTimedOut, TEXT("VoxelLand session startup exceeded its deadline."));
		}
		else
		{
			SetStatus(EVoxelLandAdmissionCode::TerrainRejected, MoveTemp(Message), Detail);
		}
	}
}

void UVoxelLandSessionSubsystem::StopTerrain()
{
	StopSpawnReservations();
	AVoxelLandWorld* Retired = TerrainWorld.Get();
	TerrainWorld = nullptr;
	if (IsValid(Retired))
	{
		Retired->OnInitializationFinished.RemoveDynamic(
			this, &UVoxelLandSessionSubsystem::HandleInitializationFinished);
		if (UWorld* World = Retired->GetWorld(); World && !World->bIsTearingDown)
		{
			Retired->Destroy();
		}
	}
}

void UVoxelLandSessionSubsystem::RetireForTravel(EVoxelLandAdmissionCode Code, FString Message)
{
	StopSession();
	SetStatus(Code, MoveTemp(Message));
}

void UVoxelLandSessionSubsystem::StopSession()
{
	++ActivationSerial;
	bSessionActive = false;
	StartupDeadline = 0.0;
	MapBinding.Reset();
	AdmissionStatus = FVoxelLandAdmissionDiagnostics::Make(EVoxelLandAdmissionCode::Inactive, {}, {});
	StopTransport();
	StopTerrain();
}

bool UVoxelLandSessionSubsystem::IsCurrent(uint64 Serial) const
{
	const UWorld* World = GetWorld();
	return bSessionActive && ActivationSerial == Serial && IsValid(World) && !World->bIsTearingDown
		&& AdmissionStatus.Code == EVoxelLandAdmissionCode::PreparingTerrain && MapBinding.IsSet()
		&& FPlatformTime::Seconds() < StartupDeadline;
}

void UVoxelLandSessionSubsystem::SetStatus(EVoxelLandAdmissionCode Code, FString Message, uint32 Detail)
{
	FVoxelLandAdmissionStatus Updated = FVoxelLandAdmissionDiagnostics::Make(
		Code, MoveTemp(Message), MapBinding.IsSet() ? MapBinding->RecipeId : FString(), Detail);
	if (AdmissionStatus.Code == Updated.Code && AdmissionStatus.Fingerprint == Updated.Fingerprint
		&& AdmissionStatus.Message == Updated.Message)
	{
		return;
	}
	const uint64 Serial = ActivationSerial;
	AdmissionStatus = Updated;
	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client)
	{
		RecordAdmissionOutcome(Code);
	}
	AdmissionChanged.Broadcast(Updated);
	if (UVoxelLandTravelSubsystem* Travel = GetTravelCoordinator();
		Travel && ActivationSerial == Serial && AdmissionStatus.Code == Updated.Code)
	{
		Travel->NotifyTerrainStatus(*this, Updated.Code, Updated.Message);
	}
}
