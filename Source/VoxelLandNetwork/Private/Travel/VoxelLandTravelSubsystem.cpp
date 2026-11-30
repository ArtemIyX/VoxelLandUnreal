#include "Travel/VoxelLandTravelSubsystem.h"

#include "Admission/VoxelLandAdmissionDiagnostics.h"
#include "Configuration/VoxelLandNetworkSettings.h"
#include "Configuration/VoxelLandProjectRecipeResolver.h"
#include "Session/VoxelLandSessionSubsystem.h"
#include "Travel/VoxelLandTravelPreflight.h"
#include "VoxelLandNetwork.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"

void UVoxelLandTravelSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	AuthoritySessionId = FGuid::NewGuid();
	SeamlessTravelStartHandle =
		FWorldDelegates::OnSeamlessTravelStart.AddUObject(this, &UVoxelLandTravelSubsystem::HandleSeamlessTravelStart);
	if (GEngine)
	{
		TravelFailureHandle =
			GEngine->OnTravelFailure().AddUObject(this, &UVoxelLandTravelSubsystem::HandleTravelFailure);
	}
}

void UVoxelLandTravelSubsystem::Deinitialize()
{
	if (GEngine && TravelFailureHandle.IsValid())
	{
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	}
	FWorldDelegates::OnSeamlessTravelStart.Remove(SeamlessTravelStartHandle);
	Pending.Reset();
	StatusChanged.Clear();
	Super::Deinitialize();
}

bool UVoxelLandTravelSubsystem::IsTickable() const
{
	return !IsTemplate() && Pending.IsSet();
}

UWorld* UVoxelLandTravelSubsystem::GetTickableGameObjectWorld() const
{
	return GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
}

TStatId UVoxelLandTravelSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelLandTravelSubsystem, STATGROUP_Tickables);
}

void UVoxelLandTravelSubsystem::Tick(float DeltaSeconds)
{
	if (Pending.IsSet() && FPlatformTime::Seconds() >= Pending->Deadline)
	{
		FailCommittedTravel(TEXT("The configured destination did not prepare its terrain before the travel deadline."));
	}
}

bool UVoxelLandTravelSubsystem::IsOwnWorld(const UWorld& World) const
{
	return GetGameInstance() && World.GetGameInstance() == GetGameInstance();
}

bool UVoxelLandTravelSubsystem::IsDestination(const UWorld& World) const
{
	return Pending.IsSet() && IsOwnWorld(World) && GetTickableGameObjectWorld() == &World
		&& FObjectKey(&World) != Pending->SourceWorld
		&& FVoxelLandProjectRecipeResolver::GetLogicalWorldPackage(World) == Pending->DestinationPackage;
}

bool UVoxelLandTravelSubsystem::IsSpawnBlocked(const UWorld& World) const
{
	if (!IsOwnWorld(World))
	{
		return false;
	}
	if (Pending.IsSet())
	{
		return !IsDestination(World)
			|| (ClaimedDestination != FObjectKey() && ClaimedDestination != FObjectKey(&World));
	}
	return bHasFailedTravelGate;
}

bool UVoxelLandTravelSubsystem::RequestTravel(
	UWorld& Source, const FString& DestinationPackage, EVoxelLandTravelMode Mode)
{
	check(IsInGameThread());
	if (!IsOwnWorld(Source) || Pending.IsSet() || bIsPreflighting)
	{
		return false;
	}
	const ENetMode NetMode = Source.GetNetMode();
	const bool bIsLocal = Mode == EVoxelLandTravelMode::Local && NetMode == NM_Standalone;
	const bool bIsServer =
		(Mode == EVoxelLandTravelMode::SeamlessServer || Mode == EVoxelLandTravelMode::NonSeamlessServer)
		&& (NetMode == NM_ListenServer || NetMode == NM_DedicatedServer);
	UVoxelLandSessionSubsystem* Session = Source.GetSubsystem<UVoxelLandSessionSubsystem>();
	if ((!bIsLocal && !bIsServer) || !Source.HasBegunPlay() || Source.bIsTearingDown
		|| GetTickableGameObjectWorld() != &Source || HasEngineTravel(Source) || !Session
		|| !FVoxelLandProjectRecipeResolver::IsBoundMap(*GetDefault<UVoxelLandNetworkSettings>(), Source))
	{
		SetTravelStatus(EVoxelLandAdmissionCode::TravelRejected,
			TEXT(
				"Travel requires an active bound source map, no existing travel, and a mode matching the authority world."));
		return false;
	}

	TGuardValue<bool> PreflightGuard(bIsPreflighting, true);
	const TWeakObjectPtr<UWorld> SourceGuard(&Source);
	FVoxelLandTravelRecord Record;
	Record.Id = FGuid::NewGuid();
	Record.SourceWorld = FObjectKey(&Source);
	Record.SourceDriver = FObjectKey(Source.GetNetDriver());
	Record.DestinationPackage = DestinationPackage;
	Record.Mode = Mode;
	FString Error;
	if (!FVoxelLandTravelPreflight::Resolve(Record, Error))
	{
		SetTravelStatus(EVoxelLandAdmissionCode::TravelRejected, MoveTemp(Error), Record.RecipeId);
		return false;
	}
	if (!SourceGuard.IsValid() || GetTickableGameObjectWorld() != &Source || Source.bIsTearingDown || Pending.IsSet()
		|| HasEngineTravel(Source))
	{
		return false;
	}
	AGameModeBase* GameMode = Source.GetAuthGameMode();
	FString URL = Record.DestinationPackage;
	if (bIsServer && !PrepareServerTravel(Source, GameMode, Mode, URL, Error))
	{
		SetTravelStatus(EVoxelLandAdmissionCode::TravelRejected, MoveTemp(Error), Record.RecipeId);
		return false;
	}
	if (!SourceGuard.IsValid() || !IsValid(Session) || GetTickableGameObjectWorld() != &Source || Source.bIsTearingDown
		|| HasEngineTravel(Source))
	{
		return false;
	}
	return CommitTravel(Source, *Session, MoveTemp(Record), URL);
}

bool UVoxelLandTravelSubsystem::PrepareServerTravel(
	UWorld& Source, AGameModeBase* GameMode, EVoxelLandTravelMode Mode, FString& URL, FString& OutError) const
{
	const bool bIsSeamless = Mode == EVoxelLandTravelMode::SeamlessServer;
	if (bIsSeamless && Source.WorldType == EWorldType::PIE)
	{
		const IConsoleVariable* PIESeamless =
			IConsoleManager::Get().FindConsoleVariable(TEXT("net.AllowPIESeamlessTravel"));
		if (!PIESeamless || !PIESeamless->GetBool())
		{
			OutError = TEXT("Enable net.AllowPIESeamlessTravel or use a standalone server for seamless travel.");
			return false;
		}
	}
	URL += bIsSeamless ? TEXT("?SeamlessTravel") : TEXT("?NoSeamlessTravel");
	if (!bIsSeamless && Source.GetNetMode() == NM_ListenServer)
	{
		URL += TEXT("?listen");
	}
	if (!IsValid(GameMode) || !GameMode->CanServerTravel(URL, true))
	{
		OutError = TEXT("The authority GameMode declined ServerTravel.");
		return false;
	}
	return true;
}

bool UVoxelLandTravelSubsystem::HasEngineTravel(const UWorld& World)
{
	const FWorldContext* Context = GEngine ? GEngine->GetWorldContextFromWorld(&World) : nullptr;
	return World.IsInSeamlessTravel() || !World.NextURL.IsEmpty() || (Context && !Context->TravelURL.IsEmpty());
}

float UVoxelLandTravelSubsystem::GetTravelTimeout()
{
	const float Timeout = GetDefault<UVoxelLandNetworkSettings>()->StartupTimeoutSeconds;
	return FMath::IsFinite(Timeout) ? FMath::Clamp(Timeout, UVoxelLandNetworkSettings::MinStartupTimeoutSeconds,
										  UVoxelLandNetworkSettings::MaxStartupTimeoutSeconds)
									: UVoxelLandNetworkSettings::MaxStartupTimeoutSeconds;
}

bool UVoxelLandTravelSubsystem::CommitTravel(
	UWorld& Source, UVoxelLandSessionSubsystem& Session, FVoxelLandTravelRecord&& Record, const FString& URL)
{
	Record.Deadline = FPlatformTime::Seconds() + GetTravelTimeout();
	const FGuid Id = Record.Id;
	const EVoxelLandTravelMode Mode = Record.Mode;
	ClaimedDestination = FObjectKey();
	RecoveringWorld = FObjectKey();
	FailedContext = {};
	bHasFailedTravelGate = false;
	Pending = MoveTemp(Record);
	UE_LOG(LogVoxelLandNetwork, Log, TEXT("TravelCommitted session=%s request=%s destination=%s mode=%d"),
		*AuthoritySessionId.ToString(), *Id.ToString(), *Pending->DestinationPackage, int32(Mode));
	SetTravelStatus(EVoxelLandAdmissionCode::TravelCommitted, {}, Pending->RecipeId);
	if (!Pending.IsSet() || Pending->Id != Id || Source.bIsTearingDown || GetTickableGameObjectWorld() != &Source)
	{
		return false;
	}
	Session.RetireForTravel(EVoxelLandAdmissionCode::TravelCommitted, {});
	if (!Pending.IsSet() || Pending->Id != Id || Source.bIsTearingDown || GetTickableGameObjectWorld() != &Source)
	{
		return false;
	}
	if (HasEngineTravel(Source))
	{
		FailCommittedTravel(TEXT("Another engine travel started while the source was closing."));
		return false;
	}
	if (Mode == EVoxelLandTravelMode::Local)
	{
		UGameplayStatics::OpenLevel(&Source, FName(*Pending->DestinationPackage), true);
		return true;
	}
	if (Source.ServerTravel(URL, true))
	{
		return true;
	}
	if (Pending.IsSet() && Pending->Id == Id)
	{
		Pending.Reset();
		BeginRecovery(
			Source, Session, TEXT("Unreal rejected ServerTravel after preflight. The source is preparing again."));
	}
	return false;
}

bool UVoxelLandTravelSubsystem::ClaimDestination(const UWorld& World, const FVoxelLandMapBinding& Binding)
{
	if (!Pending.IsSet())
	{
		return !IsSpawnBlocked(World);
	}
	if (!IsDestination(World) || IsSpawnBlocked(World))
	{
		return false;
	}
	FVoxelLandRecipeRegistration Entry;
	FString Error;
	const UVoxelLandNetworkSettings& Settings = *GetDefault<UVoxelLandNetworkSettings>();
	if (!Pending->bIsFollowingAuthority
		&& (Binding.RecipeId != Pending->RecipeId || Binding.StartupChunk != Pending->StartupChunk
			|| FVoxelLandProjectRecipeResolver::ResolveRecipe(Settings, Binding.RecipeId, Entry, Error)
				   != EVoxelLandAdmissionCode::PreparingTerrain
			|| Entry.Config.ToSoftObjectPath() != Pending->RecipePath))
	{
		FailCommittedTravel(TEXT("The destination recipe binding changed after travel preflight."));
		return false;
	}
	const FGuid Id = Pending->Id;
	ClaimedDestination = FObjectKey(&World);
	UE_LOG(LogVoxelLandNetwork, Log, TEXT("TravelPreparingDestination session=%s request=%s destination=%s"),
		*AuthoritySessionId.ToString(), *Id.ToString(), *Pending->DestinationPackage);
	SetTravelStatus(EVoxelLandAdmissionCode::TravelPreparingDestination, {}, Pending->RecipeId);
	return Pending.IsSet() && Pending->Id == Id && !World.bIsTearingDown;
}

bool UVoxelLandTravelSubsystem::AllocateGeneration(const UWorld& World, uint64& OutGeneration)
{
	if (!IsOwnWorld(World) || IsSpawnBlocked(World) || AuthorityGeneration == MAX_uint64)
	{
		return false;
	}
	OutGeneration = ++AuthorityGeneration;
	return true;
}

void UVoxelLandTravelSubsystem::NotifyTerrainStatus(
	UVoxelLandSessionSubsystem& Session, EVoxelLandAdmissionCode Code, const FString& Message)
{
	const UWorld* World = Session.GetWorld();
	if (World && !Pending.IsSet())
	{
		NotifyRecoveryStatus(*World, Code, Message);
		return;
	}
	if (!Pending.IsSet() || !World || !IsDestination(*World)
		|| (ClaimedDestination != FObjectKey() && ClaimedDestination != FObjectKey(World)))
	{
		return;
	}
	if (uint8(Code) >= uint8(EVoxelLandAdmissionCode::UnsupportedBackend))
	{
		FailCommittedTravel(
			Message.IsEmpty() ? FString(TEXT("Destination terrain preparation was rejected.")) : Message);
		return;
	}
	if (Code != EVoxelLandAdmissionCode::TerrainPrepared || ClaimedDestination != FObjectKey(World))
	{
		return;
	}
	const TOptional<FVoxelLandWorldDescriptor> Descriptor = Session.GetPreparedDescriptor();
	if (!Descriptor.IsSet() || (!Pending->bIsFollowingAuthority && Descriptor->RecipeId != Pending->RecipeId))
	{
		FailCommittedTravel(TEXT("The destination published terrain for a different travel recipe."));
		return;
	}
	const FVoxelLandTravelRecord Record = MoveTemp(Pending.GetValue());
	Pending.Reset();
	ClaimedDestination = FObjectKey();
	UE_LOG(LogVoxelLandNetwork, Log,
		TEXT("TravelDestinationReady session=%s request=%s destination=%s world=%s generation=%llu"),
		*AuthoritySessionId.ToString(), *Record.Id.ToString(), *Record.DestinationPackage,
		*Descriptor->WorldInstanceId.ToString(), Descriptor->Generation);
	SetTravelStatus(EVoxelLandAdmissionCode::TravelDestinationReady, {}, Descriptor->RecipeId);
}

void UVoxelLandTravelSubsystem::HandleSeamlessTravelStart(UWorld* World, const FString& DestinationPackage)
{
	constexpr int32 MaxMirrorPackageChars = 256;
	if (!IsValid(World) || World->GetNetMode() != NM_Client || !IsOwnWorld(*World)
		|| GetTickableGameObjectWorld() != World || Pending.IsSet() || DestinationPackage.Len() > MaxMirrorPackageChars)
	{
		return;
	}
	UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>();
	if (!Session || !Session->RequiresAdmission())
	{
		return;
	}
	FVoxelLandTravelRecord Record;
	Record.Id = FGuid::NewGuid();
	Record.SourceWorld = FObjectKey(World);
	Record.SourceDriver = FObjectKey(World->GetNetDriver());
	Record.DestinationPackage = UWorld::RemovePIEPrefix(DestinationPackage);
	Record.Mode = EVoxelLandTravelMode::SeamlessServer;
	Record.Deadline = FPlatformTime::Seconds() + GetTravelTimeout();
	Record.bIsFollowingAuthority = true;
	const FGuid Id = Record.Id;
	Pending = MoveTemp(Record);
	ClaimedDestination = FObjectKey();
	RecoveringWorld = FObjectKey();
	FailedContext = {};
	bHasFailedTravelGate = false;
	Session->RetireForTravel(EVoxelLandAdmissionCode::TravelCommitted, {});
	if (Pending.IsSet() && Pending->Id == Id)
	{
		SetTravelStatus(EVoxelLandAdmissionCode::TravelCommitted, {});
	}
}

void UVoxelLandTravelSubsystem::HandleTravelFailure(
	UWorld* World, ETravelFailure::Type FailureType, const FString& Error)
{
	if (!Pending.IsSet() || !IsValid(World) || !IsOwnWorld(*World)
		|| (GetTickableGameObjectWorld() != World && FObjectKey(World) != Pending->SourceWorld))
	{
		return;
	}
	FailCommittedTravel(FString::Printf(TEXT("Unreal travel failed (%d). %s"), int32(FailureType), *Error));
}

void UVoxelLandTravelSubsystem::FailCommittedTravel(FString Error)
{
	if (!Pending.IsSet())
	{
		return;
	}
	TGuardValue<bool> FailureGuard(bIsPreflighting, true);
	const FVoxelLandTravelRecord Record = MoveTemp(Pending.GetValue());
	UWorld* World = GetTickableGameObjectWorld();
	FailedContext.SourceWorld = Record.SourceWorld;
	FailedContext.SourceDriver = Record.SourceDriver;
	FailedContext.DestinationWorld = ClaimedDestination;
	FailedContext.CurrentWorld = FObjectKey(World);
	FailedContext.CurrentDriver = FObjectKey(World ? World->GetNetDriver() : nullptr);
	Pending.Reset();
	ClaimedDestination = FObjectKey();
	bHasFailedTravelGate = true;
	UE_LOG(LogVoxelLandNetwork, Warning, TEXT("TravelFailed session=%s request=%s destination=%s reason=%s"),
		*AuthoritySessionId.ToString(), *Record.Id.ToString(), *Record.DestinationPackage, *Error);
	if (IsValid(World) && !World->bIsTearingDown)
	{
		if (UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>())
		{
			Session->RetireForTravel(EVoxelLandAdmissionCode::TravelFailed, Error);
		}
	}
	SetTravelStatus(EVoxelLandAdmissionCode::TravelFailed, MoveTemp(Error), Record.RecipeId);
}

void UVoxelLandTravelSubsystem::SetTravelStatus(EVoxelLandAdmissionCode Code, FString Message, const FString& RecipeId)
{
	Status = FVoxelLandAdmissionDiagnostics::Make(Code, MoveTemp(Message), RecipeId);
	const FVoxelLandAdmissionStatus Published = Status;
	StatusChanged.Broadcast(Published);
}
