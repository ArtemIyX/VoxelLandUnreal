#if WITH_DEV_AUTOMATION_TESTS

#include "Configuration/VoxelLandNetworkSettings.h"
#include "Data/Assets/Graphs/VoxelLandTerrainGraph.h"
#include "Data/Graph/Schema/VoxelLandBuiltinNode.h"
#include "Data/Graph/Sources/VoxelLandGraphOutputs.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "Session/VoxelLandSessionStreamingStats.h"
#include "Session/VoxelLandSessionSubsystem.h"
#include "Session/VoxelLandSpawnSolver.h"
#include "World/Collision/VoxelLandCollisionWorldView.h"
#include "World/VoxelLandWorld.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

class FVoxelLandSpawnAdmissionCommand final : public IAutomationLatentCommand
{
public:
	enum class EScenario : uint8
	{
		Admission,
		LivePlayerDemand
	};

	FVoxelLandSpawnAdmissionCommand(FAutomationTestBase& InTest, EScenario InScenario)
		: Test(InTest)
		, Scenario(InScenario)
		, Settings(*GetMutableDefault<UVoxelLandNetworkSettings>())
		, Recipes(Settings.Recipes, TArray<FVoxelLandRecipeRegistration>())
		, Bindings(Settings.MapBindings, TArray<FVoxelLandMapBinding>())
		, Config(CreateConfig())
	{
	}

	static bool Enqueue(FAutomationTestBase& Test, EScenario Scenario)
	{
		if (!Test.TestNotNull(TEXT("Engine exists"), GEngine))
		{
			return false;
		}
		const TSharedRef<FVoxelLandSpawnAdmissionCommand> Command =
			MakeShared<FVoxelLandSpawnAdmissionCommand>(Test, Scenario);
		if (!Command->Begin())
		{
			return false;
		}
		FAutomationTestFramework::Get().EnqueueLatentCommand(Command);
		return true;
	}

	bool Begin()
	{
		const FString MapPackage =
			TEXT("/Game/VoxelLandTests/SpawnAdmission_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString RecipeId = TEXT("fixture.spawn-admission");
		FVoxelLandRecipeRegistration& Recipe = Settings.Recipes.AddDefaulted_GetRef();
		Recipe.RecipeId = RecipeId;
		Recipe.Config = TSoftObjectPtr<UVoxelLandWorldConfig>(Config.Get());
		FVoxelLandMapBinding& Binding = Settings.MapBindings.AddDefaulted_GetRef();
		Binding.Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(MapPackage + TEXT(".SessionWorld")));
		Binding.RecipeId = RecipeId;
		Binding.bEnableHeightClipmap = false;

		World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SessionWorld"), CreatePackage(*MapPackage));
		if (!Test.TestNotNull(TEXT("Spawn test world created"), World))
		{
			return false;
		}
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		Session = World->GetSubsystem<UVoxelLandSessionSubsystem>();
		Controller = World->SpawnActor<APlayerController>();
		if (!Test.TestNotNull(TEXT("Spawn session subsystem exists"), Session)
			|| !Test.TestNotNull(TEXT("Standalone player controller exists"), Controller))
		{
			Complete();
			return false;
		}
		// The fixture bypasses GameMode's player creation and has no viewport or local-player object.
		Controller->SetAsLocalPlayerController();
		if (!Test.TestTrue(
				TEXT("Standalone fixture identifies the controller as local"), Controller->IsLocalController()))
		{
			Complete();
			return false;
		}
		World->BeginPlay();
		World->GetWorldSettings()->NotifyBeginPlay();
		return true;
	}

	bool Update() override
	{
		Session->Tick(TickSeconds);
		AVoxelLandWorld* Terrain = Session->GetTerrainWorld();
		if (Terrain)
		{
			Terrain->Tick(TickSeconds);
		}
		const FVoxelLandAdmissionStatus& Status = Session->GetAdmissionStatus();
		if (uint8(Status.Code) >= uint8(ECode::UnsupportedBackend) || FPlatformTime::Seconds() >= Deadline)
		{
			Test.AddError(FString::Printf(
				TEXT("Spawn fixture timed out or failed at stage %d: %s"), int32(Stage), *Status.Message));
			return Complete();
		}
		if (!Terrain || Status.Code != ECode::TerrainPrepared)
		{
			return false;
		}

		FVoxelLandCollisionWorldView View;
		switch (Stage)
		{
			case EStage::Prepare:
				if (!BeginWarmup(*Terrain))
				{
					return Complete();
				}
				Stage = EStage::WarmFirstChunk;
				return false;
			case EStage::WarmFirstChunk:
				if (Terrain->CaptureCompleteCollisionView(WarmLease, View) != EReadiness::Ready)
				{
					return false;
				}
				if (!BeginPartialFootprint(*Terrain))
				{
					return Complete();
				}
				Stage = EStage::CompleteFootprint;
				return false;
			case EStage::CompleteFootprint:
				if (Terrain->CaptureCompleteCollisionView(StartupLease, View) != EReadiness::Ready)
				{
					return false;
				}
				if (Scenario == EScenario::Admission)
				{
					CheckSpawnLifecycle(*Terrain);
				}
				else
				{
					CheckLivePlayerDemand(*Terrain);
				}
				return Complete();
		}
		return Complete();
	}

private:
	using ECode = EVoxelLandAdmissionCode;
	using EReadiness = EVoxelLandCollisionFootprintReadiness;
	enum class EStage : uint8
	{
		Prepare,
		WarmFirstChunk,
		CompleteFootprint
	};

	static UVoxelLandWorldConfig* CreateConfig()
	{
		UVoxelLandWorldConfig* Result = NewObject<UVoxelLandWorldConfig>();
		Result->TerrainSource = EVoxelLandTerrainSource::HeightTerrain;
		Result->WorldExtent = EVoxelLandWorldExtent::Finite;
		Result->VoxelSizeCm = 100;
		Result->BaseElevationCm = SurfaceCm;
		Result->bGlobalErosion = false;
		Result->OriginXCm = -25600;
		Result->OriginYCm = -25600;
		Result->CellsX = 16;
		Result->CellsY = 16;
		Result->GridSpacingCm = 3200;

		UVoxelLandTerrainGraph* Graph = NewObject<UVoxelLandTerrainGraph>(Result);
		Graph->Nodes.SetNum(2);
		FVoxelLandGraphNodeRecord& Constant = Graph->Nodes[0];
		Constant.Id = FGuid(1, 0, 0, 1);
		Constant.OperatorId = VoxelLandBuiltinNodeId(EVoxelLandBuiltinNode::FloatConstant);
		Constant.Pins.SetNum(2);
		Constant.Pins[0].Id = FGuid(2, 0, 1, 1);
		Constant.Pins[0].FloatDefault = 0.f;
		Constant.Pins[1].Id = FGuid(2, 0, 1, 2);
		Constant.Pins[1].bOutput = true;
		FVoxelLandGraphNodeRecord& Output = Graph->Nodes[1];
		Output.Id = FGuid(1, 0, 0, 2);
		Output.OperatorId = VoxelLandBuiltinNodeId(EVoxelLandBuiltinNode::FloatOutput);
		Output.Pins.SetNum(1);
		Output.Pins[0].Id = FGuid(2, 0, 2, 1);
		FVoxelLandGraphOutputs::SetName(Output, TEXT("Height"));
		FVoxelLandGraphLinkRecord& Wire = Graph->Links.AddDefaulted_GetRef();
		Wire.SourceNode = Constant.Id;
		Wire.SourcePin = Constant.Pins[1].Id;
		Wire.TargetNode = Output.Id;
		Wire.TargetPin = Output.Pins[0].Id;
		Result->Graph = Graph;
		Result->TerrainOutputId = Output.Id;
		return Result;
	}

	bool BeginWarmup(AVoxelLandWorld& Terrain)
	{
		double ChunkCm = 0.0;
		uint64 Epoch = 0;
		if (!Test.TestTrue(
				TEXT("Prepared terrain has a placement grid"), Terrain.GetTerrainPlacementGrid(ChunkCm, Epoch)))
		{
			return false;
		}
		// Beyond the startup bubble, the sweep overlaps two canonical owners at an X seam.
		Probe.LogicalStart = FVector(4.0 * ChunkCm, 0.5 * ChunkCm, 1700.0);
		Probe.YawDegrees = 35.0;
		TArray<FVoxelLandChunkKey> Keys;
		return Test.TestTrue(TEXT("A seam probe has exactly two supported footprint owners"),
				   Terrain.CollectCollisionFootprintKeys(FVoxelLandSpawnSolver::GetLogicalBounds(Probe), Keys)
					   && Keys.Num() == 2)
			&& Test.TestTrue(TEXT("Warm only the first footprint owner"),
				Terrain.UpdateCollisionDemand(WarmLease, MakeArrayView(Keys.GetData(), 1)));
	}

	bool BeginPartialFootprint(AVoxelLandWorld& Terrain)
	{
		FVoxelLandSpawnProbe Invalid = Probe;
		Invalid.RadiusCm = 0.0;
		Test.TestFalse(
			TEXT("Invalid capsule geometry is rejected at request"), Session->RequestSpawn(*Controller, Invalid));
		CheckTerminal(TEXT("Invalid capsule geometry is terminal"));

		FVoxelLandSpawnProbe Outside = Probe;
		Outside.LogicalStart.X = 1000000.0;
		Test.TestTrue(TEXT("A well-formed probe can be checked against finite terrain"),
			Session->RequestSpawn(*Controller, Outside));
		FTransform Transform = FTransform::Identity;
		Test.TestFalse(
			TEXT("A finite unsupported footprint has no permit"), Session->TryBeginSpawn(*Controller, Transform));
		CheckTerminal(TEXT("Unsupported finite footprint is terminal"));

		if (!Test.TestTrue(TEXT("A supported seam probe is requested"), Session->RequestSpawn(*Controller, Probe)))
		{
			return false;
		}
		Test.TestFalse(
			TEXT("One ready owner cannot grant a two-owner footprint"), Session->TryBeginSpawn(*Controller, Transform));
		const FVoxelLandSpawnReservation* Reservation = Session->SpawnReservations.Find(Controller);
		if (!Test.TestTrue(TEXT("The partial footprint retains its startup demand"),
				Reservation && Reservation->bHasStartupLease && Reservation->Footprint.Num() == 2
					&& Session->GetSpawnStatus(*Controller).Code == ECode::WaitingForSpawnFootprint))
		{
			return false;
		}
		StartupLease = Reservation->StartupLease;
		FVoxelLandCollisionWorldView Partial;
		if (!Test.TestTrue(TEXT("The complete capture explicitly reports the partial footprint as pending"),
				Terrain.CaptureCompleteCollisionView(StartupLease, Partial) == EReadiness::Pending)
			|| !Test.TestTrue(TEXT("The partial data view still contains the warmed owner"),
				Terrain.CaptureCollisionView(StartupLease, Partial)))
		{
			return false;
		}
		double Density = 0.0;
		const FVector Offset(100.0, 0.0, 0.0);
		const EVoxelLandCollisionFieldStatus Left = Partial.Field->Sample(Probe.LogicalStart - Offset, Density);
		const EVoxelLandCollisionFieldStatus Right = Partial.Field->Sample(Probe.LogicalStart + Offset, Density);
		Test.TestTrue(TEXT("Exactly the prewarmed side of the seam is readable"),
			Left == EVoxelLandCollisionFieldStatus::Available && Right == EVoxelLandCollisionFieldStatus::Missing);
		Terrain.ReleaseCollisionDemand(WarmLease);
		return true;
	}

	void CheckTerminal(const TCHAR* Label)
	{
		Test.TestTrue(Label, Session->GetSpawnStatus(*Controller).Code == ECode::SpawnInvalid
								 && !Session->HasPendingSpawn(*Controller) && !Session->CanEnterWorld(Controller));
	}

	bool Claim(FTransform& Out)
	{
		if (Session->TryBeginSpawn(*Controller, Out))
		{
			return true;
		}
		const FVoxelLandAdmissionStatus Status = Session->GetSpawnStatus(*Controller);
		Test.AddError(FString::Printf(
			TEXT("A complete clear footprint did not grant a permit. Spawn code %d, session code %d, local %d. %s"),
			int32(Status.Code), int32(Session->GetAdmissionStatus().Code), Controller->IsLocalController(),
			*Status.Message));
		return false;
	}

	bool PossessAndFinish(const FTransform& Transform)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ADefaultPawn* Pawn = World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), Transform, Params);
		if (!Test.TestNotNull(TEXT("Spawned an actual pawn at the permitted position"), Pawn))
		{
			return false;
		}
		Controller->Possess(Pawn);
		return Test.TestTrue(TEXT("The intended controller possesses the actual spawned pawn"),
				   Controller->GetPawn() == Pawn && Pawn->GetController() == Controller)
			&& Test.TestTrue(
				TEXT("A correctly possessed pawn commits the permit"), Session->FinishSpawn(*Controller, Pawn));
	}

	void CheckSpawnLifecycle(AVoxelLandWorld& Terrain)
	{
		FTransform Transform;
		if (!Claim(Transform))
		{
			return;
		}
		Test.TestTrue(TEXT("Spawn is above the plane with the requested yaw"),
			Transform.GetLocation().Z > SurfaceCm + 75.0 && Transform.GetLocation().Z < SurfaceCm + 150.0
				&& FMath::IsNearlyEqual(Transform.Rotator().Yaw, Probe.YawDegrees));
		Test.TestTrue(TEXT("A claim alone does not enter the world"),
			Session->CanFinishSpawn(*Controller) && !Session->CanEnterWorld(Controller));
		FTransform Duplicate = FTransform::Identity;
		Test.TestFalse(TEXT("A permit cannot be claimed twice"), Session->TryBeginSpawn(*Controller, Duplicate));

		const FGuid RolledBackLive = Session->SpawnReservations.FindChecked(Controller).LiveLease;
		Test.TestFalse(TEXT("A failed pawn spawn rolls the permit back"), Session->FinishSpawn(*Controller, nullptr));
		Test.TestFalse(TEXT("A rolled-back permit cannot be finished"), Session->CanFinishSpawn(*Controller));
		ExpectLease(Terrain, StartupLease, true, TEXT("Pawn failure retains the original startup lease"));
		ExpectLease(Terrain, RolledBackLive, false, TEXT("Pawn failure releases the speculative live lease"));

		if (!Claim(Transform))
		{
			return;
		}
		Test.TestEqual(TEXT("A pawn retry reuses the validated pose for its still-leased footprint"),
			Session->SpawnReservations.FindChecked(Controller).PoseProofSolvesForTests, 1);
		const FVector OriginalLocalPosition = Transform.GetLocation();
		const FIntVector OriginShift(200, 0, 0);
		if (!Test.TestTrue(TEXT("Test world rebases while a permit is outstanding"),
				World->SetNewWorldOrigin(World->OriginLocation + OriginShift)))
		{
			return;
		}
		Test.TestFalse(
			TEXT("An outstanding permit cannot finish in a different origin"), Session->CanFinishSpawn(*Controller));
		Test.TestFalse(
			TEXT("Aborting the stale permit preserves startup demand"), Session->FinishSpawn(*Controller, nullptr));
		if (!Claim(Transform))
		{
			return;
		}
		Test.TestEqual(TEXT("A rebase requires a fresh pose proof"),
			Session->SpawnReservations.FindChecked(Controller).PoseProofSolvesForTests, 2);
		Test.TestTrue(TEXT("The reevaluated spawn keeps its logical position"),
			Transform.GetLocation().Equals(OriginalLocalPosition - FVector(OriginShift)));
		if (!PossessAndFinish(Transform))
		{
			return;
		}
		const FGuid FirstLive = Session->SpawnReservations.FindChecked(Controller).LiveLease;
		Test.TestTrue(TEXT("Only committed possession enters the world"), Session->CanEnterWorld(Controller));
		Test.TestFalse(TEXT("A consumed permit cannot be committed twice"),
			Session->FinishSpawn(*Controller, Controller->GetPawn()));
		ExpectLease(Terrain, StartupLease, false, TEXT("Successful possession releases the startup lease"));
		ExpectLease(Terrain, FirstLive, true, TEXT("Successful possession retains live demand"));

		APawn* FirstPawn = Controller->GetPawn();
		Controller->UnPossess();
		FirstPawn->Destroy();
		Test.TestFalse(TEXT("Unpossession immediately revokes entry"), Session->CanEnterWorld(Controller));
		if (!Test.TestTrue(
				TEXT("The same probe can request respawn before any tick"), Session->RequestSpawn(*Controller, Probe))
			|| !Claim(Transform))
		{
			return;
		}
		ExpectLease(Terrain, FirstLive, false, TEXT("Same-tick respawn releases the old live demand"));
		const FVoxelLandSpawnReservation& Respawn = Session->SpawnReservations.FindChecked(Controller);
		const FGuid RespawnStartup = Respawn.StartupLease;
		const FGuid RespawnLive = Respawn.LiveLease;
		ExpectLease(Terrain, RespawnStartup, true, TEXT("Claimed respawn owns startup demand"));
		ExpectLease(Terrain, RespawnLive, true, TEXT("Claimed respawn owns speculative live demand"));
		Session->CancelSpawn(*Controller);
		ExpectLease(Terrain, RespawnStartup, false, TEXT("Cancelling releases startup demand"));
		ExpectLease(Terrain, RespawnLive, false, TEXT("Cancelling releases speculative live demand"));
		Test.TestFalse(TEXT("Cancelled permit cannot finish"), Session->CanFinishSpawn(*Controller));
		Test.TestFalse(TEXT("Cancelled request leaves no pending spawn"), Session->HasPendingSpawn(*Controller));

		FVoxelLandSpawnProbe Air = Probe;
		Air.LogicalStart.Z = 1800.0;
		Air.DepthCm = 100.0;
		Test.TestTrue(TEXT("A fully in-bounds air probe is well formed"), Session->RequestSpawn(*Controller, Air));
		Test.TestFalse(TEXT("Complete collision data alone cannot place a pawn in empty air"),
			Session->TryBeginSpawn(*Controller, Transform));
		CheckTerminal(TEXT("A complete footprint without upward support is terminal"));
	}

	void CheckLivePlayerDemand(AVoxelLandWorld& Terrain)
	{
		FTransform Transform;
		if (!Claim(Transform) || !PossessAndFinish(Transform))
		{
			return;
		}
		APawn& Pawn = *Controller->GetPawn();
		const FGuid Lease = Session->SpawnReservations.FindChecked(Controller).LiveLease;
		Session->Tick(TickSeconds);

		FVoxelLandSessionStreamingStats Stats;
		if (!Test.TestTrue(TEXT("Active pawn exposes a bounded live lease and chunk size"),
				Session->GetStreamingStats(Stats) && Stats.ActivePlayers == 1 && Stats.LiveLeases == 1
					&& Stats.StartupLeases == 0 && Stats.CollisionLeases == 1 && Stats.ChunkSizeCm > 0.0))
		{
			return;
		}
		const double ChunkCm = Stats.ChunkSizeCm;
		const double HeightCm = Pawn.GetActorLocation().Z + double(World->OriginLocation.Z);
		const auto MovePawn = [&](double LogicalX)
		{
			const FVector LogicalPosition(LogicalX, 0.5 * ChunkCm, HeightCm);
			Test.TestTrue(TEXT("Move the possessed pawn"), Pawn.SetActorLocation(
				LogicalPosition - FVector(World->OriginLocation), false, nullptr, ETeleportType::TeleportPhysics));
			Session->Tick(TickSeconds);
		};

		MovePawn(-2.75 * ChunkCm);
		FIntVector Center;
		int32 KeyCount = 0;
		if (!Test.TestTrue(TEXT("Crossing to negative X uses the floor chunk and renews a 3D data bubble"),
				Session->GetPlayerLiveDemand(*Controller, Center, KeyCount) && Center == FIntVector(-3, 0, 0)
					&& KeyCount == 27))
		{
			return;
		}
		const FIntVector NegativeCenter = Center;
		Test.TestTrue(TEXT("Movement keeps the same consumer lease ID"),
			Session->SpawnReservations.FindChecked(Controller).LiveLease == Lease);
		ExpectLease(Terrain, Lease, true, TEXT("The moved bubble remains capturable under its existing lease"));

		MovePawn(-100.5 * ChunkCm);
		const FVoxelLandSpawnReservation& Rejected = Session->SpawnReservations.FindChecked(Controller);
		const TOptional<FIntVector> RejectedCenter = Rejected.LastAttemptedLiveCenter;
		const double Retry = Rejected.NextLiveDemandRetry;
		if (!Test.TestTrue(TEXT("An unsupported destination retains the admitted bubble and records retry"),
				RejectedCenter.IsSet() && RejectedCenter.GetValue() == FIntVector(-101, 0, 0)
					&& Session->GetPlayerLiveDemand(*Controller, Center, KeyCount) && Center == NegativeCenter
					&& KeyCount == 27))
		{
			return;
		}

		MovePawn(-2.25 * ChunkCm);
		if (!Test.TestTrue(TEXT("Rebase the world while staying in the same logical chunk"),
				World->SetNewWorldOrigin(World->OriginLocation + FIntVector(int32(4.0 * ChunkCm), 0, 0))))
		{
			return;
		}
		Session->Tick(TickSeconds);
		const FVoxelLandSpawnReservation& SameChunk = Session->SpawnReservations.FindChecked(Controller);
		Test.TestTrue(TEXT("Within-chunk movement and origin rebase do not retry or replace live demand"),
			SameChunk.LiveLease == Lease && SameChunk.LastAttemptedLiveCenter == RejectedCenter
				&& SameChunk.NextLiveDemandRetry == Retry && Session->GetPlayerLiveDemand(*Controller, Center, KeyCount)
				&& Center == NegativeCenter && KeyCount == 27);

		// The finite grid starts at chunk -8. Its first full halo is in chunk -7.
		MovePawn(-7.5 * ChunkCm);
		Test.TestTrue(TEXT("The finite edge retains only the supported nine-key slice"),
			Session->GetPlayerLiveDemand(*Controller, Center, KeyCount) && Center == FIntVector(-8, 0, 0)
				&& KeyCount == 9 && Session->GetStreamingStats(Stats) && Stats.UniqueLeasedChunks == 9
				&& Stats.CollisionLeases == 1);

		CheckPlayerCapacity();
		Test.TestTrue(TEXT("Destroy the active controller to exercise player departure"), Controller->Destroy());
		Session->Tick(TickSeconds);
		ExpectLease(Terrain, Lease, false, TEXT("Controller departure releases moved live demand"));
		Test.TestTrue(TEXT("Departure clears the player reservation and all collision demand"),
			Session->GetStreamingStats(Stats) && Stats.ActivePlayers == 0 && Stats.PendingPlayers == 0
				&& Stats.LiveLeases == 0 && Stats.StartupLeases == 0 && Stats.CollisionLeases == 0
				&& Stats.UniqueLeasedChunks == 0);
	}

	void CheckPlayerCapacity()
	{
		APlayerController* Others[4] = {};
		for (APlayerController*& Other : Others)
		{
			Other = World->SpawnActor<APlayerController>();
			if (!Test.TestNotNull(TEXT("Create additional controller for the admission cap"), Other))
			{
				return;
			}
		}
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Others) - 1; ++Index)
		{
			Test.TestTrue(TEXT("Reserve one of the remaining three player slots"), Session->RequestSpawn(*Others[Index], Probe));
		}
		APlayerController& Fifth = *Others[3];
		Test.TestFalse(TEXT("A fifth player cannot reserve beyond the four-player cap"), Session->RequestSpawn(Fifth, Probe));
		Test.TestTrue(TEXT("The fifth player gets an explicit capacity status"),
			Session->GetSpawnStatus(Fifth).Code == ECode::SpawnCapacity);
		Session->CancelSpawn(*Others[0]);
		Test.TestTrue(TEXT("Cancelling frees a slot for the fifth player"), Session->RequestSpawn(Fifth, Probe));
		for (APlayerController* Other : Others)
		{
			Session->CancelSpawn(*Other);
			Other->Destroy();
		}
	}

	void ExpectLease(AVoxelLandWorld& Terrain, const FGuid& Id, bool bExpected, const TCHAR* Label)
	{
		FVoxelLandCollisionWorldView View;
		Test.TestTrue(Label, Id.IsValid() && Terrain.CaptureCollisionView(Id, View) == bExpected);
	}

	bool Complete()
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		World->RemoveFromRoot();
		return true;
	}

	static constexpr float TickSeconds = 1.0f / 60.0f;
	static constexpr int32 SurfaceCm = 1150;
	FAutomationTestBase& Test;
	const EScenario Scenario;
	UVoxelLandNetworkSettings& Settings;
	TGuardValue<TArray<FVoxelLandRecipeRegistration>> Recipes;
	TGuardValue<TArray<FVoxelLandMapBinding>> Bindings;
	TStrongObjectPtr<UVoxelLandWorldConfig> Config;
	UWorld* World = nullptr;
	UVoxelLandSessionSubsystem* Session = nullptr;
	APlayerController* Controller = nullptr;
	const FGuid WarmLease = FGuid::NewGuid();
	FGuid StartupLease;
	FVoxelLandSpawnProbe Probe;
	const double Deadline = FPlatformTime::Seconds() + 30.0;
	EStage Stage = EStage::Prepare;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSpawnAdmissionTest, "VoxelLand.Network.SpawnAdmission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandSpawnAdmissionTest::RunTest(const FString&)
{
	using FCommand = FVoxelLandSpawnAdmissionCommand;
	return FCommand::Enqueue(*this, FCommand::EScenario::Admission);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandLivePlayerDemandTest, "VoxelLand.Network.LivePlayerDemand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandLivePlayerDemandTest::RunTest(const FString&)
{
	using FCommand = FVoxelLandSpawnAdmissionCommand;
	return FCommand::Enqueue(*this, FCommand::EScenario::LivePlayerDemand);
}

#endif
