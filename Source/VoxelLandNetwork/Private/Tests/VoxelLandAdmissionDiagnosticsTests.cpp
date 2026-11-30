#if WITH_DEV_AUTOMATION_TESTS

#include "Admission/VoxelLandAdmissionDiagnostics.h"
#include "Session/VoxelLandIrisDriverCheck.h"
#include "Session/VoxelLandSessionSubsystem.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandAdmissionStatusTest, "VoxelLand.Network.AdmissionStatus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandAdmissionStatusTest::RunTest(const FString&)
{
	using ECode = EVoxelLandAdmissionCode;
	const FString RecipeId = TEXT("fixture.rolling-hills");
	const ECode Codes[] = {ECode::Inactive, ECode::WaitingForDriver, ECode::WaitingForDescriptor,
		ECode::PreparingTerrain, ECode::TerrainPrepared, ECode::UnsupportedBackend, ECode::StartupTimedOut,
		ECode::InvalidRegistry, ECode::UnknownRecipe, ECode::MissingRecipe, ECode::TerrainRejected, ECode::DuplicateTerrain};
	const uint8 StableValues[] = {0, 1, 2, 3, 4, 32, 33, 34, 35, 36, 37, 38};
	const TCHAR* const StableNames[] = {TEXT("Inactive"), TEXT("WaitingForDriver"), TEXT("WaitingForDescriptor"),
		TEXT("PreparingTerrain"), TEXT("TerrainPrepared"), TEXT("UnsupportedBackend"), TEXT("StartupTimedOut"),
		TEXT("InvalidRegistry"), TEXT("UnknownRecipe"), TEXT("MissingRecipe"), TEXT("TerrainRejected"), TEXT("DuplicateTerrain")};
	static_assert(UE_ARRAY_COUNT(Codes) == UE_ARRAY_COUNT(StableValues));
	static_assert(UE_ARRAY_COUNT(Codes) == UE_ARRAY_COUNT(StableNames));

	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Codes); ++Index)
	{
		const ECode Code = Codes[Index];
		const bool bIsError = StableValues[Index] >= 32;
		const FString Message = bIsError ? TEXT("Development-only detail") : FString();
		const FVoxelLandAdmissionStatus Status = FVoxelLandAdmissionDiagnostics::Make(Code, Message, RecipeId);
		const FString ExpectedTag = FString(bIsError ? TEXT("VoxelLand.Network.Error.") : TEXT("VoxelLand.Network.State."))
			+ StableNames[Index];
		TestEqual(TEXT("Enum value remains stable"), static_cast<uint8>(Status.Code), StableValues[Index]);
		TestEqual(TEXT("Native tag remains stable"), Status.Tag.ToString(), ExpectedTag);
		TestEqual(TEXT("Contextual message is returned intact"), Status.Message, Message);
		TestEqual(TEXT("Only terminal errors have a diagnostic fingerprint"), Status.Fingerprint != 0, bIsError);
	}

	constexpr uint32 Detail = 9;
	const FVoxelLandAdmissionStatus Original = FVoxelLandAdmissionDiagnostics::Make(
		ECode::TerrainRejected, TEXT("Local path A:/Fixtures/A"), RecipeId, Detail);
	const FVoxelLandAdmissionStatus SameFailure = FVoxelLandAdmissionDiagnostics::Make(
		ECode::TerrainRejected, TEXT("Local path B:/Fixtures/B"), RecipeId, Detail);
	TestEqual(TEXT("Message text and paths cannot affect the fingerprint"), Original.Fingerprint, SameFailure.Fingerprint);
	TestNotEqual(TEXT("A different recipe changes the fingerprint"), Original.Fingerprint,
		FVoxelLandAdmissionDiagnostics::Make(ECode::TerrainRejected, {}, TEXT("fixture.other"), Detail).Fingerprint);
	TestNotEqual(TEXT("A different stage detail changes the fingerprint"), Original.Fingerprint,
		FVoxelLandAdmissionDiagnostics::Make(ECode::TerrainRejected, {}, RecipeId, Detail + 1).Fingerprint);
	TestNotEqual(TEXT("A different classification changes the fingerprint"), Original.Fingerprint,
		FVoxelLandAdmissionDiagnostics::Make(ECode::UnknownRecipe, {}, RecipeId, Detail).Fingerprint);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandIrisReadinessTest, "VoxelLand.Network.DriverReadiness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandIrisReadinessTest::RunTest(const FString&)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Probe world created"), World))
	{
		return false;
	}

	FString Message = TEXT("stale error");
	TestTrue(TEXT("A world without a driver request starts standalone"),
		FVoxelLandIrisDriverCheck::Probe(*World, Message) == EVoxelLandIrisDriverState::Standalone);
	TestTrue(TEXT("Ordinary standalone startup has no Iris error"), Message.IsEmpty());

	World->URL.AddOption(TEXT("listen"));
	Message = TEXT("stale error");
	TestTrue(TEXT("A pending listen world with no gameplay driver waits"),
		FVoxelLandIrisDriverCheck::Probe(*World, Message) == EVoxelLandIrisDriverState::Waiting);
	TestTrue(TEXT("A pending driver is not an unsupported-backend error"), Message.IsEmpty());
	World->DestroyWorld(false);
	World->RemoveFromRoot();

	UWorld* Preview = UWorld::CreateWorld(EWorldType::GamePreview, false);
	if (TestNotNull(TEXT("Preview world created"), Preview))
	{
		TestNull(TEXT("Unsupported preview worlds do not instantiate admission"), Preview->GetSubsystem<UVoxelLandSessionSubsystem>());
		Preview->DestroyWorld(false);
		Preview->RemoveFromRoot();
	}
	return true;
}

#endif
