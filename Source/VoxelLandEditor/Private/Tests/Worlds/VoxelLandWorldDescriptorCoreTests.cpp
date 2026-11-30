#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Assets/Materials/VoxelLandMaterialSetup.h"
#include "Data/Field/Chunks/VoxelLandChunkData.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "World/VoxelLandWorld.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

class FVoxelLandWorldDescriptorCoreCommand final : public IAutomationLatentCommand
{
public:
	FVoxelLandWorldDescriptorCoreCommand(FAutomationTestBase& InTest, UWorld& InWorld, AVoxelLandWorld& InActor,
		UVoxelLandWorldConfig& InRecipe)
		: Test(InTest), World(InWorld), Actor(InActor), Recipe(&InRecipe)
	{
	}

	static constexpr uint64 SeedBits = 0xfedcba9876543210ull;

	bool Begin()
	{
		static_assert(sizeof(Recipe->Seed) == sizeof(SeedBits));
		FMemory::Memcpy(&Recipe->Seed, &SeedBits, sizeof(SeedBits));
		Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		return Test.TestTrue(TEXT("World Config starts through the local descriptor path"),
			Actor.InitializeFromConfig(Recipe.Get(), FIntVector::ZeroValue));
	}

	bool Update() override
	{
		Actor.Tick(TickInterval);
		if (FPlatformTime::Seconds() > Deadline)
		{
			Test.AddError(FString::Printf(TEXT("Descriptor world timed out in phase %d: %s"), int32(Phase),
				*Actor.LastInitializationError));
			return Finish();
		}
		if (Actor.bInitializing)
		{
			return false;
		}

		switch (Phase)
		{
			case EPhase::Local:
				return AfterLocal();
			case EPhase::Replay:
				return AfterReplay();
			case EPhase::WrongProgram:
				return AfterWrongProgram();
			case EPhase::WrongPrepass:
				CheckMismatch(TEXT("A modified prepass hash rejects the replacement"));
				return Finish();
		}
		return Finish();
	}

	bool Finish()
	{
		Actor.Shutdown();
		World.DestroyWorld(false);
		GEngine->DestroyWorldContext(&World);
		World.RemoveFromRoot();
		return true;
	}

private:
	enum class EPhase : uint8
	{
		Local,
		Replay,
		WrongProgram,
		WrongPrepass
	};

	using FChunk = TSharedPtr<const FVoxelLandChunkData, ESPMode::ThreadSafe>;
	static constexpr double TimeoutSeconds = 25.0;
	static constexpr float TickInterval = 1.f / 60.f;

	bool AfterLocal()
	{
		const TOptional<FVoxelLandWorldDescriptor> Applied = Actor.GetAppliedWorldDescriptor();
		const TOptional<FVoxelLandGenerationEvidence> Evidence = Actor.GetGenerationEvidence();
		if (!Test.TestTrue(TEXT("Startup published a descriptor and evidence"), Applied.IsSet() && Evidence.IsSet()))
		{
			Test.AddError(Actor.LastInitializationError);
			return Finish();
		}
		const FChunk Chunk = Actor.FindChunk(FVoxelLandChunkKey{});
		if (!Chunk)
		{
			return false;
		}

		Published = Applied.GetValue();
		LocalChunk = Chunk;
		Test.TestEqual(TEXT("Local descriptor uses the whole signed seed bit pattern"), Published.SeedBits, SeedBits);
		Test.TestTrue(TEXT("Published descriptor carries the generated evidence"), Published.ExpectedEvidence == *Evidence);
		Test.TestTrue(TEXT("Evidence is versioned and well formed"),
			Evidence->Version == FVoxelLandGenerationEvidence::CurrentVersion && Evidence->IsWellFormed());
		Test.TestTrue(TEXT("Evidence records the resolved terrain source"), Evidence->TerrainSource == Recipe->TerrainSource);
		Test.TestTrue(TEXT("Evidence records the resolved extent"), Evidence->WorldExtent == Recipe->WorldExtent);
		const bool bIsFiniteHeight = !Recipe->IsDirectDensity() && !Recipe->IsInfinite();
		Test.TestEqual(TEXT("Only finite Height has a prepass, including with erosion disabled"),
			Evidence->HasPrepass(), bIsFiniteHeight);
		if (bIsFiniteHeight)
		{
			Test.TestTrue(TEXT("Finite terrain includes a computed prepass digest"), Evidence->PrepassHash != 0);
		}
		else
		{
			Test.TestEqual(TEXT("A mode without a prepass uses no digest"), Evidence->PrepassHash, uint64(0));
		}

		Recipe->Seed = 777;
		Recipe->MaterialSetup = NewObject<UVoxelLandMaterialSetup>(Recipe.Get());
		Recipe->TerrainAmbientOcclusionStrength = 0.75f;
		Phase = EPhase::Replay;
		return StartReplacement(Published, TEXT("Replay the descriptor with different cosmetic settings and recipe seed"));
	}

	bool AfterReplay()
	{
		const TOptional<FVoxelLandWorldDescriptor> Applied = Actor.GetAppliedWorldDescriptor();
		const TOptional<FVoxelLandGenerationEvidence> Evidence = Actor.GetGenerationEvidence();
		if (!Test.TestTrue(TEXT("Replay completed successfully"), Actor.LastInitializationError.IsEmpty()
				&& Actor.GetLastDescriptorValidation() == EVoxelLandDescriptorValidation::Success
				&& Applied.IsSet() && Evidence.IsSet()))
		{
			Test.AddError(Actor.LastInitializationError);
			return Finish();
		}
		const FChunk Chunk = Actor.FindChunk(FVoxelLandChunkKey{});
		if (!Chunk)
		{
			return false;
		}

		Test.TestTrue(TEXT("Replay used a new chunk object"), LocalChunk != Chunk);
		Test.TestEqual(TEXT("Replay creates the same chunk hash"), Chunk->Hash, LocalChunk->Hash);
		Test.TestTrue(TEXT("Replay creates identical density and halo samples"), Chunk->Density == LocalChunk->Density);
		Test.TestTrue(TEXT("Cosmetic settings leave generation evidence identical"), *Evidence == Published.ExpectedEvidence);
		Test.TestEqual(TEXT("Replay preserves the world instance ID"), Applied->WorldInstanceId, Published.WorldInstanceId);
		Test.TestEqual(TEXT("Replay preserves generation"), Applied->Generation, Published.Generation);
		Test.TestEqual(TEXT("Descriptor seed overrides the recipe's local seed"), Applied->SeedBits, SeedBits);
		ReplayChunk = Chunk;
		CheckSynchronousRejections();

		FVoxelLandWorldDescriptor Invalid = Published;
		++Invalid.Generation;
		Invalid.ExpectedEvidence.ProgramFingerprint ^= 1;
		Phase = EPhase::WrongProgram;
		return StartReplacement(Invalid, TEXT("A well-formed program mismatch reaches evidence comparison"));
	}

	bool AfterWrongProgram()
	{
		CheckMismatch(TEXT("A modified program fingerprint rejects the replacement"));
		if (!Published.ExpectedEvidence.HasPrepass())
		{
			return Finish();
		}
		FVoxelLandWorldDescriptor Invalid = Published;
		++Invalid.Generation;
		Invalid.ExpectedEvidence.PrepassHash ^= 1;
		Phase = EPhase::WrongPrepass;
		return StartReplacement(Invalid, TEXT("A well-formed prepass mismatch reaches evidence comparison"));
	}

	bool StartReplacement(const FVoxelLandWorldDescriptor& Descriptor, const TCHAR* Message)
	{
		Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		if (!Test.TestTrue(Message, Actor.InitializeFromDescriptor(Recipe.Get(), Descriptor, FIntVector::ZeroValue)))
		{
			Test.AddError(Actor.LastInitializationError);
			return Finish();
		}
		return false;
	}

	void CheckSynchronousRejections()
	{
		using EResult = EVoxelLandDescriptorValidation;
		FVoxelLandWorldDescriptor Invalid = Published;
		++Invalid.Generation;
		++Invalid.ProtocolVersion;
		CheckInvalid(Recipe.Get(), Invalid, EResult::UnsupportedProtocol, TEXT("Malformed protocol is rejected synchronously"));
		CheckInvalid(nullptr, Published, EResult::InvalidRecipe, TEXT("Missing recipe is rejected synchronously"));

		Invalid = Published;
		Invalid.ExpectedEvidence.WorldExtent = Recipe->IsInfinite() ? EVoxelLandWorldExtent::Finite : EVoxelLandWorldExtent::Infinite;
		Invalid.ExpectedEvidence.PrepassHash = 0;
		CheckInvalid(Recipe.Get(), Invalid, EResult::EvidenceMismatch, TEXT("Wrong recipe extent is rejected synchronously"));

		Invalid = Published;
		FVoxelLandParameterOverride& Unrecognized = Invalid.Overrides.AddDefaulted_GetRef();
		Unrecognized.ParameterId = FGuid(0x776f726c, 0x64646573, 0x63726970, 0x746f7231);
		CheckInvalid(Recipe.Get(), Invalid, EResult::UnsupportedRecipeOverride,
			TEXT("An override absent from the recipe is rejected synchronously"));
		CheckStillPublished();
	}

	void CheckInvalid(UVoxelLandWorldConfig* Config, const FVoxelLandWorldDescriptor& Descriptor,
		EVoxelLandDescriptorValidation Expected, const TCHAR* Message)
	{
		Test.TestFalse(Message, Actor.InitializeFromDescriptor(Config, Descriptor, FIntVector::ZeroValue));
		Test.TestTrue(TEXT("Synchronous rejection has the expected validation code"),
			Actor.GetLastDescriptorValidation() == Expected);
		Test.TestFalse(TEXT("Synchronous rejection leaves no initialization pending"), Actor.bInitializing);
	}

	void CheckMismatch(const TCHAR* Message)
	{
		Test.TestTrue(Message, Actor.GetLastDescriptorValidation() == EVoxelLandDescriptorValidation::EvidenceMismatch);
		Test.TestFalse(TEXT("Evidence rejection explains the mismatch"), Actor.LastInitializationError.IsEmpty());
		CheckStillPublished();
	}

	void CheckStillPublished()
	{
		const TOptional<FVoxelLandWorldDescriptor> Active = Actor.GetAppliedWorldDescriptor();
		Test.TestTrue(TEXT("Rejection retains the applied descriptor and evidence"),
			Active.IsSet() && Active->Generation == Published.Generation
				&& Active->WorldInstanceId == Published.WorldInstanceId && Active->ExpectedEvidence == Published.ExpectedEvidence);
		Test.TestTrue(TEXT("Rejection preserves the active startup chunk object"),
			Actor.FindChunk(FVoxelLandChunkKey{}) == ReplayChunk);
	}

	FAutomationTestBase& Test;
	UWorld& World;
	AVoxelLandWorld& Actor;
	TStrongObjectPtr<UVoxelLandWorldConfig> Recipe;
	FVoxelLandWorldDescriptor Published;
	FChunk LocalChunk;
	FChunk ReplayChunk;
	EPhase Phase = EPhase::Local;
	double Deadline = 0.0;
};

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FVoxelLandWorldDescriptorCoreTest, "VoxelLand.WorldDescriptor.Core",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FVoxelLandWorldDescriptorCoreTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Finite.Height"), TEXT("Infinite.Height"), TEXT("Finite.DirectDensity"), TEXT("Infinite.DirectDensity")};
	Commands = Names;
}

bool FVoxelLandWorldDescriptorCoreTest::RunTest(const FString& Parameters)
{
	const bool bIsDirect = Parameters.EndsWith(TEXT("DirectDensity"));
	const TCHAR* Path = bIsDirect
		? TEXT("/VoxelLand/Examples/TerrainMaterials/WC_DensityMaterials.WC_DensityMaterials")
		: TEXT("/VoxelLand/Examples/WC_RollingHills.WC_RollingHills");
	const UVoxelLandWorldConfig* Source = LoadObject<UVoxelLandWorldConfig>(nullptr, Path);
	if (!TestNotNull(TEXT("Shipped recipe exists"), Source) || !TestNotNull(TEXT("Engine exists"), GEngine))
	{
		return false;
	}

	TStrongObjectPtr<UVoxelLandWorldConfig> Recipe(DuplicateObject(Source, GetTransientPackage()));
	Recipe->WorldExtent = Parameters.StartsWith(TEXT("Infinite"))
		? EVoxelLandWorldExtent::Infinite : EVoxelLandWorldExtent::Finite;
	Recipe->bGlobalErosion = false;
	Recipe->HorizontalRadius = 1;
	Recipe->VerticalRadius = 1;
	if (bIsDirect)
	{
		Recipe->DensityBounds.MinChunk = FIntVector(-4);
		Recipe->DensityBounds.MaxChunkExclusive = FIntVector(4);
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient game world created"), World))
	{
		return false;
	}
	World->AddToRoot();
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	AVoxelLandWorld* Actor = World->SpawnActor<AVoxelLandWorld>();
	if (!TestNotNull(TEXT("Terrain actor spawned"), Actor))
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		World->RemoveFromRoot();
		return false;
	}
	Actor->bDataOnly = true;
	Actor->DispatchBeginPlay();
	static_cast<void>(TestFalse(TEXT("BeginPlay does not start generation"), Actor->HasWorldStateForTests()));

	const TSharedRef<FVoxelLandWorldDescriptorCoreCommand> Command =
		MakeShared<FVoxelLandWorldDescriptorCoreCommand>(*this, *World, *Actor, *Recipe);
	if (!Command->Begin())
	{
		AddError(Actor->LastInitializationError);
		Command->Finish();
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(Command);
	return true;
}

#endif
