#if WITH_DEV_AUTOMATION_TESTS

#include "Configuration/VoxelLandProjectRecipeResolver.h"
#include "Configuration/VoxelLandNetworkSettings.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Engine/World.h"
#include "GameMapsSettings.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandRecipeRegistryTest, "VoxelLand.Network.RecipeRegistry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandRecipeRegistryTest::RunTest(const FString&)
{
	using ECode = EVoxelLandAdmissionCode;
	UVoxelLandNetworkSettings* Settings = NewObject<UVoxelLandNetworkSettings>();
	FVoxelLandRecipeRegistration Rolling;
	Rolling.RecipeId = TEXT("fixture.rolling-hills");
	Rolling.Config = TSoftObjectPtr<UVoxelLandWorldConfig>(
		FSoftObjectPath(TEXT("/VoxelLand/Examples/WC_RollingHills.WC_RollingHills")));
	FVoxelLandRecipeRegistration Density;
	Density.RecipeId = TEXT("fixture.density");
	Density.Config = TSoftObjectPtr<UVoxelLandWorldConfig>(FSoftObjectPath(
		TEXT("/VoxelLand/Examples/TerrainMaterials/WC_DensityMaterials.WC_DensityMaterials")));
	Settings->Recipes = {Rolling, Density};

	FVoxelLandRecipeRegistration Resolved;
	FString Error;
	TestTrue(TEXT("Known recipe resolves through the local registry"),
		FVoxelLandProjectRecipeResolver::ResolveRecipe(*Settings, Rolling.RecipeId, Resolved, Error) == ECode::PreparingTerrain);
	TestEqual(TEXT("The stable ID is preserved"), Resolved.RecipeId, Rolling.RecipeId);
	TestTrue(TEXT("The configured asset path is returned"), Resolved.Config == Rolling.Config);
	TestNotNull(TEXT("The shipped recipe loads through its registered reference"), Resolved.Config.LoadSynchronous());
	Settings->Recipes.Swap(0, 1);
	TestTrue(TEXT("Registration order does not change resolution"),
		FVoxelLandProjectRecipeResolver::ResolveRecipe(*Settings, Rolling.RecipeId, Resolved, Error) == ECode::PreparingTerrain
			&& Resolved.Config == Rolling.Config);
	TestTrue(TEXT("Unregistered recipe fails with a typed error"),
		FVoxelLandProjectRecipeResolver::ResolveRecipe(*Settings, TEXT("fixture.unknown"), Resolved, Error) == ECode::UnknownRecipe);
	TestTrue(TEXT("The missing recipe is named"), Error.Contains(TEXT("fixture.unknown")));
	TestTrue(TEXT("A failed lookup preserves the caller's previous recipe"), Resolved.Config == Rolling.Config);

	Settings->Recipes.Add(Rolling);
	TestTrue(TEXT("Duplicate IDs fail the registry"),
		FVoxelLandProjectRecipeResolver::ResolveRecipe(*Settings, Rolling.RecipeId, Resolved, Error) == ECode::InvalidRegistry);
	Settings->Recipes = {Rolling};
	Settings->Recipes[0].Config.Reset();
	TestTrue(TEXT("An empty registered recipe asset is rejected"),
		FVoxelLandProjectRecipeResolver::ResolveRecipe(*Settings, Rolling.RecipeId, Resolved, Error) == ECode::InvalidRegistry);
	Settings->Recipes = {Rolling};
	Settings->Recipes[0].RecipeId = TEXT("/Game/overridden");
	TestTrue(TEXT("A recipe ID cannot be an asset path"),
		FVoxelLandProjectRecipeResolver::ResolveRecipe(*Settings, Rolling.RecipeId, Resolved, Error) == ECode::InvalidRegistry);
	Settings->Recipes.SetNum(UVoxelLandNetworkSettings::MaxRecipeCount + 1);
	TestTrue(TEXT("Registry size limit is enforced before lookup"),
		FVoxelLandProjectRecipeResolver::ResolveRecipe(*Settings, Rolling.RecipeId, Resolved, Error) == ECode::InvalidRegistry);
	Settings->Recipes = {Rolling};

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString MapName = TEXT("DescriptorBound_") + Suffix;
	const FString LogicalPackage = TEXT("/Game/VoxelLandTests/") + MapName;
	const FString PiePackage = TEXT("/Game/VoxelLandTests/UEDPIE_2_") + MapName;
	UWorld* PieWorld = NewObject<UWorld>(CreatePackage(*PiePackage), FName(*MapName));
	UWorld* UnboundWorld = NewObject<UWorld>(CreatePackage(*(LogicalPackage + TEXT("_Other"))), FName(*MapName));
	const FSoftObjectPath Alias(LogicalPackage + TEXT(".DifferentObjectName"));
	FVoxelLandMapBinding Map;
	Map.Map = TSoftObjectPtr<UWorld>(Alias);
	Map.RecipeId = Rolling.RecipeId;
	Map.StartupChunk = FIntVector(4, -2, 7);
	Settings->MapBindings = {Map};

	FVoxelLandMapBinding Captured;
	TestTrue(TEXT("PIE world finds the binding through its logical package"),
		FVoxelLandProjectRecipeResolver::IsBoundMap(*Settings, *PieWorld));
	TestTrue(TEXT("Map object alias resolves by package to the configured recipe"),
		FVoxelLandProjectRecipeResolver::CaptureMap(*Settings, *PieWorld, Captured, Error) == ECode::WaitingForDriver);
	TestEqual(TEXT("Capture preserves configured startup coordinates"), Captured.StartupChunk, Map.StartupChunk);
	TestEqual(TEXT("Capture preserves stable recipe ID"), Captured.RecipeId, Rolling.RecipeId);
	TestFalse(TEXT("Unrelated map is outside admission"), FVoxelLandProjectRecipeResolver::IsBoundMap(*Settings, *UnboundWorld));
	TestTrue(TEXT("Unrelated maps stay inactive"),
		FVoxelLandProjectRecipeResolver::CaptureMap(*Settings, *UnboundWorld, Captured, Error) == ECode::Inactive);

	Settings->MapBindings.Add(Map);
	Settings->MapBindings[1].Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(LogicalPackage + TEXT(".OtherAlias")));
	TestTrue(TEXT("Two aliases of the same long package are duplicate bindings"),
		FVoxelLandProjectRecipeResolver::CaptureMap(*Settings, *PieWorld, Captured, Error) == ECode::InvalidRegistry);
	Settings->MapBindings.SetNum(1);
	UGameMapsSettings* MapSettings = GetMutableDefault<UGameMapsSettings>();
	const TGuardValue<FSoftObjectPath> TransitionMap(MapSettings->TransitionMap, Alias);
	TestFalse(TEXT("Transition maps are excluded even if registered"),
		FVoxelLandProjectRecipeResolver::IsBoundMap(*Settings, *PieWorld));
	TestTrue(TEXT("A transition package cannot begin admission"),
		FVoxelLandProjectRecipeResolver::CaptureMap(*Settings, *PieWorld, Captured, Error) == ECode::Inactive);
	return true;
}

#endif
