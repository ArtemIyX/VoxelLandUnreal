#if WITH_DEV_AUTOMATION_TESTS

#include "Configuration/VoxelLandNetworkSettings.h"
#include "Data/Field/Chunks/VoxelLandChunkKey.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Session/VoxelLandSessionSubsystem.h"
#include "World/VoxelLandWorld.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"

class FVoxelLandStandaloneSessionCommand final : public IAutomationLatentCommand
{
public:
	explicit FVoxelLandStandaloneSessionCommand(FAutomationTestBase& InTest)
		: Test(InTest)
		, Settings(*GetMutableDefault<UVoxelLandNetworkSettings>())
		, Recipes(Settings.Recipes, TArray<FVoxelLandRecipeRegistration>())
		, Bindings(Settings.MapBindings, TArray<FVoxelLandMapBinding>())
	{
	}

	bool Begin()
	{
		const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString BoundPackage = TEXT("/Game/VoxelLandTests/StandaloneBound_") + Suffix;
		const FString UnrelatedPackage = TEXT("/Game/VoxelLandTests/StandaloneUnrelated_") + Suffix;
		FVoxelLandMapBinding Binding;
		Binding.Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(BoundPackage + TEXT(".SessionWorld")));
		Binding.RecipeId = RecipeId;
		Settings.MapBindings.Add(Binding);

		BoundWorld = CreateWorld(BoundPackage);
		UnrelatedWorld = CreateWorld(UnrelatedPackage);
		if (!Test.TestNotNull(TEXT("Bound test world created"), BoundWorld)
			|| !Test.TestNotNull(TEXT("Unrelated test world created"), UnrelatedWorld))
		{
			CleanUp();
			return false;
		}
		Bound = BoundWorld->GetSubsystem<UVoxelLandSessionSubsystem>();
		Unrelated = UnrelatedWorld->GetSubsystem<UVoxelLandSessionSubsystem>();
		Controller = BoundWorld->SpawnActor<APlayerController>();
		const APlayerController* OtherController = UnrelatedWorld->SpawnActor<APlayerController>();
		if (!Test.TestNotNull(TEXT("Bound map has the world subsystem"), Bound)
			|| !Test.TestNotNull(TEXT("Unrelated map has the idle subsystem"), Unrelated)
			|| !Test.TestNotNull(TEXT("Bound map has an ordinary PlayerController"), Controller)
			|| !Test.TestNotNull(TEXT("Unrelated map has an ordinary PlayerController"), OtherController))
		{
			CleanUp();
			return false;
		}

		Test.TestTrue(TEXT("Bound map needs admission before world BeginPlay"), Bound->RequiresAdmission());
		Test.TestFalse(TEXT("New host controller cannot enter while the terrain is unprepared"), Bound->CanEnterWorld(Controller));
		Test.TestFalse(TEXT("Unrelated map does not need terrain admission"), Unrelated->RequiresAdmission());
		Test.TestTrue(TEXT("Unrelated map is pass-through for its controller"), Unrelated->CanEnterWorld(OtherController));
		Observer = Bound->OnAdmissionChanged().AddRaw(this, &FVoxelLandStandaloneSessionCommand::RecordStatus);
		StartPlay(*BoundWorld);
		StartPlay(*UnrelatedWorld);
		Test.TestTrue(TEXT("Activation starts by waiting for world mode detection"),
			Bound->GetAdmissionStatus().Code == EVoxelLandAdmissionCode::WaitingForDriver);
		Test.TestTrue(TEXT("No world or descriptor publishes while waiting"),
			Bound->GetTerrainWorld() == nullptr && !Bound->GetPreparedDescriptor().IsSet());
		Test.TestTrue(TEXT("Unrelated map stays inactive after BeginPlay"),
			Unrelated->GetAdmissionStatus().Code == EVoxelLandAdmissionCode::Inactive && Unrelated->GetTerrainWorld() == nullptr);
		Test.TestFalse(TEXT("Host retry is unavailable while startup is in progress"), Bound->RetryPreparation());

		Bound->Tick(TickSeconds);
		const FVoxelLandAdmissionStatus& Failure = Bound->GetAdmissionStatus();
		Test.TestTrue(TEXT("Unregistered bound recipe reaches the typed failure"), Failure.Code == EVoxelLandAdmissionCode::UnknownRecipe);
		Test.TestEqual(TEXT("Terminal state exposes a native error tag"), Failure.Tag.ToString(), FString(TEXT("VoxelLand.Network.Error.UnknownRecipe")));
		Test.TestTrue(TEXT("Terminal state names the bound recipe"), Failure.Message.Contains(RecipeId));
		Test.TestFalse(TEXT("No admission after terminal failure"), Bound->CanEnterWorld(Controller));
		Test.TestTrue(TEXT("No startup world leaks from a recipe lookup failure"),
			Bound->GetTerrainWorld() == nullptr && !Bound->GetPreparedDescriptor().IsSet());

		FVoxelLandRecipeRegistration Recipe;
		Recipe.RecipeId = RecipeId;
		Recipe.Config = TSoftObjectPtr<UVoxelLandWorldConfig>(
			FSoftObjectPath(TEXT("/VoxelLand/Examples/WC_RollingHills.WC_RollingHills")));
		Settings.Recipes.Add(Recipe);
		if (!Test.TestTrue(TEXT("Host may retry a failed startup after supplying the recipe"), Bound->RetryPreparation()))
		{
			CleanUp();
			return false;
		}
		Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		return true;
	}

	bool Update() override
	{
		Bound->Tick(TickSeconds);
		AVoxelLandWorld* Terrain = Bound->GetTerrainWorld();
		if (Terrain)
		{
			Terrain->Tick(TickSeconds);
		}
		const FVoxelLandAdmissionStatus& Status = Bound->GetAdmissionStatus();
		if (Status.Code == EVoxelLandAdmissionCode::TerrainPrepared)
		{
			return CheckPrepared();
		}
		if (uint8(Status.Code) >= uint8(EVoxelLandAdmissionCode::UnsupportedBackend)
			|| FPlatformTime::Seconds() >= Deadline)
		{
			Test.AddError(FString::Printf(TEXT("The standalone retry did not prepare its descriptor: %s"), *Status.Message));
			CleanUp();
			return true;
		}
		return false;
	}

private:
	static constexpr float TickSeconds = 1.f / 60.f;
	static constexpr double TimeoutSeconds = 30.0;

	static UWorld* CreateWorld(const FString& LongPackageName)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SessionWorld"), CreatePackage(*LongPackageName));
		if (World)
		{
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
		}
		return World;
	}

	static void StartPlay(UWorld& World)
	{
		World.BeginPlay();
		World.GetWorldSettings()->NotifyBeginPlay();
	}

	static void DestroyWorld(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		World->RemoveFromRoot();
	}

	static int32 CountTerrain(UWorld& World)
	{
		int32 Count = 0;
		for (TActorIterator<AVoxelLandWorld> It(&World); It; ++It)
		{
			++Count;
		}
		return Count;
	}

	void RecordStatus(const FVoxelLandAdmissionStatus& Status)
	{
		States.Add(Status.Code);
	}

	bool CheckPrepared()
	{
		const TOptional<FVoxelLandWorldDescriptor> Descriptor = Bound->GetPreparedDescriptor();
		Test.TestTrue(TEXT("Automatically prepared descriptor names the registered recipe"),
			Descriptor.IsSet() && Descriptor->RecipeId == RecipeId
				&& Descriptor->ExpectedEvidence.Version == FVoxelLandGenerationEvidence::CurrentVersion);
		Test.TestEqual(TEXT("Only one terrain actor was automatically created in the bound world"), CountTerrain(*BoundWorld), 1);
		Test.TestEqual(TEXT("Unrelated world never receives terrain"), CountTerrain(*UnrelatedWorld), 0);
		Test.TestTrue(TEXT("A bound controller still requires the spawn admission path"), Bound->RequiresAdmission());
		Test.TestFalse(TEXT("Prepared evidence alone does not release controller admission"), Bound->CanEnterWorld(Controller));
		Test.TestTrue(TEXT("Host observer sees waiting, failure, preparation and completion"),
			States.Contains(EVoxelLandAdmissionCode::WaitingForDriver) && States.Contains(EVoxelLandAdmissionCode::UnknownRecipe)
				&& States.Contains(EVoxelLandAdmissionCode::PreparingTerrain)
				&& States.Contains(EVoxelLandAdmissionCode::TerrainPrepared));
		CleanUp();
		return true;
	}

	void CleanUp()
	{
		if (Bound && Observer.IsValid())
		{
			Bound->OnAdmissionChanged().Remove(Observer);
		}
		DestroyWorld(UnrelatedWorld);
		DestroyWorld(BoundWorld);
	}

	FAutomationTestBase& Test;
	UVoxelLandNetworkSettings& Settings;
	TGuardValue<TArray<FVoxelLandRecipeRegistration>> Recipes;
	TGuardValue<TArray<FVoxelLandMapBinding>> Bindings;
	const FString RecipeId = TEXT("fixture.standalone");
	TArray<EVoxelLandAdmissionCode> States;
	UWorld* BoundWorld = nullptr;
	UWorld* UnrelatedWorld = nullptr;
	UVoxelLandSessionSubsystem* Bound = nullptr;
	UVoxelLandSessionSubsystem* Unrelated = nullptr;
	APlayerController* Controller = nullptr;
	FDelegateHandle Observer;
	double Deadline = 0.0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandStandaloneSessionTest, "VoxelLand.Network.Standalone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandStandaloneSessionTest::RunTest(const FString&)
{
	if (!TestNotNull(TEXT("Engine exists"), GEngine))
	{
		return false;
	}
	const TSharedRef<FVoxelLandStandaloneSessionCommand> Command = MakeShared<FVoxelLandStandaloneSessionCommand>(*this);
	if (!Command->Begin())
	{
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(Command);
	return true;
}

#endif
