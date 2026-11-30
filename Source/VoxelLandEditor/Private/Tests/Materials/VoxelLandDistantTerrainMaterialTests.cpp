#if WITH_DEV_AUTOMATION_TESTS

#include "Materials/VoxelLandDistantTerrainMaterialBuilder.h"

#include "Rendering/Distant/VoxelLandDistantTerrainMaterial.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "MaterialShared.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "ShaderCompiler.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantTerrainMaterialTest, "VoxelLand.Horizon.Material",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDistantTerrainMaterialTest::RunTest(const FString& Parameters)
{
	UMaterial* Material = FVoxelLandDistantTerrainMaterialBuilder::Build(*GetTransientPackage(), NAME_None);
	if (!TestNotNull(TEXT("Distant master material builds"), Material))
	{
		return false;
	}
	const UMaterialEditorOnlyData& Outputs = *Material->GetEditorOnlyData();
	TestNotNull(TEXT("Height pages drive world-position offset"), Outputs.WorldPositionOffset.Expression);
	TestNotNull(TEXT("Halo height gradients drive the normal"), Outputs.Normal.Expression);
	TestNotNull(TEXT("Macro color page drives albedo"), Outputs.BaseColor.Expression);
	TestNotNull(TEXT("Handoff controls the horizon opacity mask"), Outputs.OpacityMask.Expression);
	TestEqual(TEXT("The horizon master is masked"), Material->GetBlendMode(), BLEND_Masked);
	if (FApp::CanEverRender() && !GUsingNullRHI)
	{
		Material->CacheShaders(EMaterialShaderPrecompileMode::Default);
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		const FMaterialResource* Resource = Material->GetMaterialResource(GMaxRHIShaderPlatform);
		if (!TestNotNull(TEXT("Distant material has an active-platform shader map"), Resource))
		{
			return false;
		}
		for (const FString& Error : Resource->GetCompileErrors())
		{
			AddError(Error);
		}
		TestTrue(TEXT("Distant material finished compiling"), Resource->IsGameThreadShaderMapComplete());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandCreateDistantTerrainMaster, "VoxelLand.Horizon.CreateMaster",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandCreateDistantTerrainMaster::RunTest(const FString& Parameters)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("VoxelLandCreateDistantTerrainMaster")))
	{
		return true;
	}
	using FParams = FVoxelLandDistantTerrainMaterial;
	if (FPackageName::DoesPackageExist(FParams::MasterPackage))
	{
		AddError(TEXT("Distant master already exists and was left intact."));
		return false;
	}
	UMaterial* Material = FVoxelLandDistantTerrainMaterialBuilder::CreateSharedMaster();
	if (!TestNotNull(TEXT("Create the shared distant terrain master"), Material))
	{
		return false;
	}
	UPackage* Package = Material->GetOutermost();
	const FString Filename =
		FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true))
	{
		AddError(TEXT("Could not create the distant master package directory."));
		return false;
	}
	FAssetRegistryModule::AssetCreated(Material);
	Package->MarkPackageDirty();
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	return TestTrue(
		TEXT("Save the shared distant terrain master"), UPackage::SavePackage(Package, Material, *Filename, SaveArgs));
}

#endif
