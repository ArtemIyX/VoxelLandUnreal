#if WITH_DEV_AUTOMATION_TESTS

#include "Configuration/VoxelLandNetworkSettings.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Session/VoxelLandSessionSubsystem.h"
#include "Travel/VoxelLandTravelSubsystem.h"
#include "Engine/ChildConnection.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/NetworkDelegates.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandTravelLifecycleTest, "VoxelLand.Network.Travel.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandTravelLifecycleTest::RunTest(const FString&)
{
	using ECode = EVoxelLandAdmissionCode;
	if (!TestNotNull(TEXT("Engine exists"), GEngine))
	{
		return false;
	}

	const FString PackageName = TEXT("/Game/VoxelLandTests/Travel_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString TransitionPackage = PackageName + TEXT("_Transition");
	const FString NonMapPackage = TEXT("/VoxelLand/Examples/WC_RollingHills");
	TStrongObjectPtr<UVoxelLandWorldConfig> Config(NewObject<UVoxelLandWorldConfig>());
	FVoxelLandRecipeRegistration Recipe;
	Recipe.RecipeId = TEXT("fixture.travel");
	Recipe.Config = TSoftObjectPtr<UVoxelLandWorldConfig>(Config.Get());
	FVoxelLandMapBinding Binding;
	Binding.Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(PackageName + TEXT(".TravelSource")));
	Binding.RecipeId = Recipe.RecipeId;
	Binding.StartupChunk = FIntVector(2, -3, 1);
	FVoxelLandMapBinding NonMapBinding = Binding;
	NonMapBinding.Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(NonMapPackage + TEXT(".WC_RollingHills")));
	const FSoftObjectPath TransitionPath(TransitionPackage + TEXT(".TravelTransition"));
	FVoxelLandMapBinding TransitionBinding = Binding;
	TransitionBinding.Map = TSoftObjectPtr<UWorld>(TransitionPath);
	UVoxelLandNetworkSettings& Settings = *GetMutableDefault<UVoxelLandNetworkSettings>();
	TGuardValue<TArray<FVoxelLandRecipeRegistration>> Recipes(Settings.Recipes, TArray<FVoxelLandRecipeRegistration>{Recipe});
	TGuardValue<TArray<FVoxelLandMapBinding>> Bindings(Settings.MapBindings,
		TArray<FVoxelLandMapBinding>{Binding, NonMapBinding, TransitionBinding});
	TGuardValue<FSoftObjectPath> TransitionMap(GetMutableDefault<UGameMapsSettings>()->TransitionMap, TransitionPath);

	const auto EncryptionToken = FNetDelegates::OnReceivedNetworkEncryptionToken;
	const auto EncryptionAck = FNetDelegates::OnReceivedNetworkEncryptionAck;
	const auto EncryptionFailure = FNetDelegates::OnReceivedNetworkEncryptionFailure;
	TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>(GEngine));
	Instance->InitializeStandalone(TEXT("TravelSource"), CreatePackage(*PackageName));
	FWorldContext* Context = Instance->GetWorldContext();
	UWorld* Source = Instance->GetWorld();
	TArray<UWorld*> SyntheticWorlds;
	ON_SCOPE_EXIT
	{
		Context->SetCurrentWorld(Source);
		for (UWorld* World : SyntheticWorlds)
		{
			World->DestroyWorld(false);
			World->RemoveFromRoot();
		}
		Source->DestroyWorld(false);
		Instance->Shutdown();
		GEngine->DestroyWorldContext(Source);
		Source->RemoveFromRoot();
		FNetDelegates::OnReceivedNetworkEncryptionToken = EncryptionToken;
		FNetDelegates::OnReceivedNetworkEncryptionAck = EncryptionAck;
		FNetDelegates::OnReceivedNetworkEncryptionFailure = EncryptionFailure;
	};

	Source->InitializeActorsForPlay(FURL());
	Source->BeginPlay();
	Source->GetWorldSettings()->NotifyBeginPlay();
	UVoxelLandTravelSubsystem* Travel = Instance->GetSubsystem<UVoxelLandTravelSubsystem>();
	UVoxelLandSessionSubsystem* SourceSession = Source->GetSubsystem<UVoxelLandSessionSubsystem>();
	if (!TestNotNull(TEXT("Game instance has a travel coordinator"), Travel)
		|| !TestNotNull(TEXT("Source has an admission subsystem"), SourceSession))
	{
		return false;
	}

	const ECode SourceCode = SourceSession->GetAdmissionStatus().Code;
	TestTrue(TEXT("The source began normal startup"), SourceCode == ECode::WaitingForDriver);
	TestTrue(TEXT("The invalid destination is an existing local asset package"), FPackageName::DoesPackageExist(NonMapPackage));
	TestFalse(TEXT("A URL with options fails preflight"), Travel->RequestTravel(*Source, PackageName + TEXT("?listen"), EVoxelLandTravelMode::Local));
	TestFalse(TEXT("An existing non-map asset package fails preflight"), Travel->RequestTravel(*Source, NonMapPackage, EVoxelLandTravelMode::Local));
	TestTrue(TEXT("Rejected preflight leaves the source admission and launch gate intact"),
		Travel->GetTravelStatus().Code == ECode::TravelRejected && !Travel->IsTickable()
			&& !Travel->IsSpawnBlocked(*Source) && SourceSession->GetAdmissionStatus().Code == SourceCode);

	uint64 SourceGeneration = 0;
	TestTrue(TEXT("The source receives its first authority generation"),
		Travel->AllocateGeneration(*Source, SourceGeneration) && SourceGeneration == 1);
	const FGuid SessionId = Travel->GetAuthoritySessionId();
	TestTrue(TEXT("The game instance has an authority session identity"), SessionId.IsValid());

	const auto CreateWorld = [&](const FName Name, UPackage& Package, bool bOwned)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name, &Package);
		if (World)
		{
			if (bOwned)
			{
				World->SetGameInstance(Instance.Get());
			}
			SyntheticWorlds.Add(World);
		}
		return World;
	};
	UWorld* Destination = CreateWorld(TEXT("TravelDestination"), *Source->GetOutermost(), true);
	UWorld* Sibling = CreateWorld(TEXT("TravelSibling"), *Source->GetOutermost(), true);
	UWorld* Transition = CreateWorld(TEXT("TravelTransition"), *CreatePackage(*TransitionPackage), true);
	UWorld* Foreign = CreateWorld(TEXT("TravelForeign"), *Source->GetOutermost(), false);
	if (!TestNotNull(TEXT("Restart destination exists"), Destination)
		|| !TestNotNull(TEXT("Stale same-package sibling exists"), Sibling)
		|| !TestNotNull(TEXT("Transition world exists"), Transition)
		|| !TestNotNull(TEXT("Foreign world exists"), Foreign))
	{
		return false;
	}
	UVoxelLandSessionSubsystem* DestinationSession = Destination->GetSubsystem<UVoxelLandSessionSubsystem>();
	UVoxelLandSessionSubsystem* SiblingSession = Sibling->GetSubsystem<UVoxelLandSessionSubsystem>();
	UVoxelLandSessionSubsystem* TransitionSession = Transition->GetSubsystem<UVoxelLandSessionSubsystem>();
	if (!TestNotNull(TEXT("Destination has admission"), DestinationSession)
		|| !TestNotNull(TEXT("Sibling has admission"), SiblingSession)
		|| !TestNotNull(TEXT("Transition has a dormant subsystem"), TransitionSession))
	{
		return false;
	}

	// Seed only the committed record. Engine map loading and actual possession run in the live travel matrix.
	const auto BeginPending = [&]()
	{
		FVoxelLandTravelRecord Record;
		Record.Id = FGuid::NewGuid();
		Record.SourceWorld = FObjectKey(Source);
		Record.DestinationPackage = PackageName;
		Record.RecipeId = Recipe.RecipeId;
		Record.RecipePath = Recipe.Config.ToSoftObjectPath();
		Record.StartupChunk = Binding.StartupChunk;
		Record.Deadline = FPlatformTime::Seconds() + 30.0;
		const FGuid Id = Record.Id;
		Travel->Pending = MoveTemp(Record);
		Travel->ClaimedDestination = FObjectKey();
		Travel->RecoveringWorld = FObjectKey();
		Travel->FailedContext = {};
		Travel->bHasFailedTravelGate = false;
		Travel->SetTravelStatus(ECode::TravelCommitted, {}, Recipe.RecipeId);
		return Id;
	};
	const FGuid Request = BeginPending();
	TestFalse(TEXT("A launch record rejects a second request"), Travel->RequestTravel(*Source, PackageName, EVoxelLandTravelMode::Local));
	if (!TestTrue(TEXT("The first launch remains pending"), Travel->Pending.IsSet() && Travel->Pending->Id == Request))
	{
		return false;
	}
	TestTrue(TEXT("Even a same-map restart blocks the previous source object"), Travel->IsSpawnBlocked(*Source));
	TestFalse(TEXT("The old source cannot claim its own package as a destination"), Travel->ClaimDestination(*Source, Binding));
	TestFalse(TEXT("A same-package foreign world cannot claim"), Travel->ClaimDestination(*Foreign, Binding));
	TestFalse(TEXT("Foreign worlds are outside this coordinator's spawn gate"), Travel->IsSpawnBlocked(*Foreign));

	Context->SetCurrentWorld(Transition);
	TestTrue(TEXT("The transition map is blocked even when registered"), Travel->IsSpawnBlocked(*Transition));
	TestFalse(TEXT("A package with the destination prefix is not the destination"), Travel->ClaimDestination(*Transition, Binding));
	TransitionSession->OnWorldBeginPlay(*Transition);
	TestTrue(TEXT("The transition never begins terrain preparation"),
		TransitionSession->GetAdmissionStatus().Code == ECode::Inactive && TransitionSession->GetTerrainWorld() == nullptr);
	uint64 RejectedGeneration = 999;
	TestFalse(TEXT("Transition cannot allocate authority generation"), Travel->AllocateGeneration(*Transition, RejectedGeneration));
	TestEqual(TEXT("Rejected allocation leaves caller generation untouched"), RejectedGeneration, uint64(999));

	Context->SetCurrentWorld(Destination);
	if (!TestTrue(TEXT("The exact current destination claims the frozen recipe"), Travel->ClaimDestination(*Destination, Binding)))
	{
		return false;
	}
	TestFalse(TEXT("The claimed world may prepare and admit after its normal gates"), Travel->IsSpawnBlocked(*Destination));
	TestTrue(TEXT("The stale same-package sibling remains blocked"), Travel->IsSpawnBlocked(*Sibling));
	TestFalse(TEXT("A stale same-package sibling cannot steal destination claim"), Travel->ClaimDestination(*Sibling, Binding));
	Travel->NotifyTerrainStatus(*SourceSession, ECode::TerrainRejected, TEXT("stale source completion"));
	Travel->NotifyTerrainStatus(*SiblingSession, ECode::TerrainRejected, TEXT("stale sibling completion"));
	if (!TestTrue(TEXT("Terminal callbacks from retired or sibling worlds leave the live claim intact"),
			Travel->Pending.IsSet() && Travel->Pending->Id == Request
				&& Travel->GetTravelStatus().Code == ECode::TravelPreparingDestination))
	{
		return false;
	}
	uint64 DestinationGeneration = 0;
	TestTrue(TEXT("The destination receives the next generation in the same authority session"),
		Travel->AllocateGeneration(*Destination, DestinationGeneration) && DestinationGeneration == SourceGeneration + 1
			&& Travel->GetAuthoritySessionId() == SessionId);

	AddExpectedError(TEXT("did not prepare its terrain before the travel deadline"), EAutomationExpectedErrorFlags::Contains, 1);
	Travel->Pending->Deadline = 0.0;
	Travel->Tick(0.0f);
	TestTrue(TEXT("Expiry discards the pending request and closes destination admission"),
		!Travel->IsTickable() && Travel->GetTravelStatus().Code == ECode::TravelFailed
			&& Travel->IsSpawnBlocked(*Destination));
	Travel->NotifyTerrainStatus(*DestinationSession, ECode::TerrainPrepared, {});
	TestTrue(TEXT("A late destination callback cannot reopen an expired launch"),
		!Travel->IsTickable() && Travel->GetTravelStatus().Code == ECode::TravelFailed
			&& Travel->IsSpawnBlocked(*Destination));

	BeginPending();
	FVoxelLandMapBinding Changed = Binding;
	++Changed.StartupChunk.X;
	AddExpectedError(TEXT("destination recipe binding changed after travel preflight"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Destination rejects a changed binding before claiming"), Travel->ClaimDestination(*Destination, Changed));
	TestTrue(TEXT("Binding drift discards the request and leaves admission closed"),
		!Travel->IsTickable() && Travel->GetTravelStatus().Code == ECode::TravelFailed
			&& Travel->IsSpawnBlocked(*Destination));

	Destination->InitializeActorsForPlay(FURL());
	Destination->BeginPlay();
	Destination->GetWorldSettings()->NotifyBeginPlay();
	UClass* DriverClass = LoadClass<UNetDriver>(nullptr, TEXT("/Script/OnlineSubsystemUtils.IpNetDriver"));
	if (!TestNotNull(TEXT("An IP driver class exists for the synthetic client"), DriverClass))
	{
		return false;
	}
	{
		UNetDriver* Driver = NewObject<UNetDriver>(Destination, DriverClass);
		Driver->ServerConnection = NewObject<UChildConnection>(Driver);
		Destination->SetNetDriver(Driver);
		ON_SCOPE_EXIT
		{
			Destination->SetNetDriver(nullptr);
			Driver->ServerConnection = nullptr;
		};
		TestTrue(TEXT("The current failed client world has started"), Destination->HasBegunPlay()
			&& Destination->GetNetMode() == NM_Client);

		const FGuid LoadRequest = BeginPending();
		Travel->HandleTravelFailure(Sibling, ETravelFailure::LoadMapFailure, TEXT("stale world load"));
		Travel->HandleTravelFailure(Foreign, ETravelFailure::LoadMapFailure, TEXT("foreign world load"));
		if (!TestTrue(TEXT("Stale and foreign load failures leave the current launch pending"),
				Travel->Pending.IsSet() && Travel->Pending->Id == LoadRequest))
		{
			return false;
		}
		TestFalse(TEXT("A pending launch cannot be reset"), Travel->ResetFailedTravel(*Destination));
		AddExpectedError(TEXT("fixture destination failed to load"), EAutomationExpectedErrorFlags::Contains, 1);
		Travel->HandleTravelFailure(Destination, ETravelFailure::LoadMapFailure, TEXT("fixture destination failed to load"));
		TestTrue(TEXT("The current engine load failure retires terrain and fails admission closed"),
			!Travel->IsTickable() && Travel->GetTravelStatus().Code == ECode::TravelFailed
				&& Travel->GetTravelStatus().Message.Contains(TEXT("fixture destination failed to load"))
				&& Travel->IsSpawnBlocked(*Destination) && DestinationSession->GetAdmissionStatus().Code == ECode::TravelFailed
				&& DestinationSession->GetTerrainWorld() == nullptr);
		TestFalse(TEXT("The failed current client world cannot reopen its connection"), Travel->ResetFailedTravel(*Destination));
		TestFalse(TEXT("A foreign world cannot reset the travel failure"), Travel->ResetFailedTravel(*Foreign));
		TestFalse(TEXT("A noncurrent authority world cannot reset the travel failure"), Travel->ResetFailedTravel(*Sibling));
	}

	Context->SetCurrentWorld(Sibling);
	TestFalse(TEXT("A replacement authority world must start before recovery"), Travel->ResetFailedTravel(*Sibling));
	Sibling->InitializeActorsForPlay(FURL());
	Sibling->BeginPlay();
	Sibling->GetWorldSettings()->NotifyBeginPlay();
	if (!TestTrue(TEXT("A fresh started bound authority world may request recovery"), Travel->ResetFailedTravel(*Sibling)))
	{
		return false;
	}
	TestTrue(TEXT("Recovery re-enters normal preparation without reusing a terrain descriptor"),
		Travel->GetTravelStatus().Code == ECode::TravelSourceRecovering
			&& SiblingSession->GetAdmissionStatus().Code == ECode::WaitingForDriver
			&& SiblingSession->GetTerrainWorld() == nullptr && !SiblingSession->GetPreparedDescriptor().IsSet());
	return true;
}

#endif
