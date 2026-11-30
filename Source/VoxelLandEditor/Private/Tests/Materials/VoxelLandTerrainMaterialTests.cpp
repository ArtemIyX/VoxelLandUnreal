#include "Materials/VoxelLandTerrainMaterialBuilder.h"

#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Rendering/Materials/VoxelLandTerrainMaterial.h"
#include "Rendering/Components/VoxelLandChunkComponent.h"
#include "Engine/Texture2DArray.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RHI.h"
#include "ShaderCompiler.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandTerrainMaterialLibraryTest, "VoxelLand.Materials.MasterMaterial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandTerrainMaterialLibraryTest::RunTest(const FString& Parameters)
{
	UVoxelLandMaterialPalette* Palette = NewObject<UVoxelLandMaterialPalette>();
	Palette->BakedSlots.AddDefaulted(2);
	Palette->BakedSlots[0].TilePeriodCm = 125.0;
	Palette->BakedSlots[1].TilePeriodCm = 470.5;
	Palette->BakedSlots[1].Tint = FLinearColor(0.75f, 0.5f, 0.25f, 1.0f);
	Palette->BakedSlots[1].HeightBlendContrast = 0.625f;
	const FLinearColor Periods = FVoxelLandTerrainMaterial::PeriodGroup(*Palette, 0);
	TestEqual(TEXT("Independent periods and unused channels retain the fallback period"), Periods,
		FLinearColor(125.0f, 470.5f, 125.0f, 125.0f));
	TestEqual(TEXT("Tint and height contrast occupy one unsampled uniform"),
		FVoxelLandTerrainMaterial::SlotTintContrast(*Palette, 1), FLinearColor(0.75f, 0.5f, 0.25f, 0.625f));

	constexpr int32 FixtureSize = 4;
	constexpr int32 FixtureLayers = 2;
	Palette->BaseColorArray = UTexture2DArray::CreateTransient(FixtureSize, FixtureSize, FixtureLayers);
	Palette->NormalArray = UTexture2DArray::CreateTransient(FixtureSize, FixtureSize, FixtureLayers);
	Palette->ORMHArray = UTexture2DArray::CreateTransient(FixtureSize, FixtureSize, FixtureLayers);
	Palette->NormalArray->SRGB = false;
	Palette->ORMHArray->SRGB = false;

	UMaterial* Master = FVoxelLandTerrainMaterialBuilder::Build(Palette, TEXT("TerrainMaterialTest"), *Palette);
	if (!TestNotNull(TEXT("Master material builds from three array resources"), Master))
	{
		return false;
	}

	TArray<FMaterialParameterInfo> TextureParameters;
	TArray<FGuid> TextureParameterIds;
	Master->GetAllTextureParameterInfo(TextureParameters, TextureParameterIds);
	TestEqual(TEXT("Only base color, normal and ORMH are bound as textures"), TextureParameters.Num(), 3);
	Palette->MasterMaterial = Master;
	TestNotNull(TEXT("Shared render instance accepts the generated master"),
		FVoxelLandTerrainMaterial::CreateInstance(Palette, *Palette));

	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("Shader compilation coverage requires a rendering RHI."));
		return true;
	}

	UMaterial* RenderMaterial = FVoxelLandTerrainMaterialBuilder::LoadSharedMaster();
	if (!RenderMaterial)
	{
		RenderMaterial = Master;
	}
	RenderMaterial->CacheShaders(EMaterialShaderPrecompileMode::Default);
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
	const FMaterialResource* Resource = RenderMaterial->GetMaterialResource(GMaxRHIShaderPlatform);
	if (!TestNotNull(TEXT("Master has a resource for the active RHI"), Resource))
	{
		return false;
	}
	for (const FString& Error : Resource->GetCompileErrors())
	{
		AddError(Error);
	}
	TestTrue(
		TEXT("Shader compiler finished the active material shader map"), Resource->IsGameThreadShaderMapComplete());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandTerrainLogicalOriginTest, "VoxelLand.Materials.LogicalOrigin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandTerrainLogicalOriginTest::RunTest(const FString& Parameters)
{
	UVoxelLandChunkComponent* Component = NewObject<UVoxelLandChunkComponent>();
	const FVector3d Origin(-2147000123.125, 2147000521.625, -1000402.0625);
	FVoxelLandTerrainMaterial::SetLogicalOrigin(*Component, Origin);
	const TArray<float>& Data = Component->GetCustomPrimitiveData().Data;
	const int32 LowIndex = FVoxelLandTerrainMaterial::LogicalOriginLowIndex;
	if (!TestTrue(TEXT("Both high and low position uniforms are stored"), Data.Num() >= LowIndex + 4))
	{
		return false;
	}
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		const double Reconstructed =
			double(Data[FVoxelLandTerrainMaterial::LogicalOriginHighIndex + Axis]) + double(Data[LowIndex + Axis]);
		TestEqual(
			TEXT("A negative or positive large origin retains fractional centimeters"), Reconstructed, Origin[Axis]);
	}

	FVoxelLandTerrainMaterial::SetLogicalOrigin(*Component, FVector3d::ZeroVector);
	TestEqual(TEXT("Reused component clears the previous high part"), Data[0], 0.0f);
	TestEqual(TEXT("Reused component clears the previous low part"), Data[LowIndex], 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSingleSurfaceDrawTest, "VoxelLand.Materials.SingleSurfaceDraw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandSingleSurfaceDrawTest::RunTest(const FString&)
{
	UMaterialInterface* Blend = UMaterial::GetDefaultMaterial(MD_Surface);
	UMaterialInterface* Single = UMaterialInstanceDynamic::Create(Blend, GetTransientPackage());
	UVoxelLandChunkComponent* Terrain = NewObject<UVoxelLandChunkComponent>();
	UVoxelLandChunkComponent* Curtain = NewObject<UVoxelLandChunkComponent>();
	Terrain->SetTerrainMaterials(Blend, Single, 128);
	Curtain->SetTerrainMaterials(Blend, Single, 128);
	auto Uniform = MakeShared<FVoxelLandMeshData, ESPMode::ThreadSafe>();
	FVoxelLandMeshVertex A, B, C;
	B.Position.X = 1.0f;
	C.Position.Y = 1.0f;
	Uniform->Vertices = {A, B, C, A, B, C};
	Uniform->Indices = {0, 1, 2};
	Uniform->Bounds += A.Position;
	Uniform->Bounds += B.Position;
	Uniform->Bounds += C.Position;
	FVoxelLandMaterialBlend Pure;
	Pure.Slots[0] = 127;
	Pure.Slots[1] = 43;
	Pure.Weights[0] = FVoxelLandMaterialBlend::WeightSum;
	FVoxelLandMaterialBlend Other = Pure;
	Other.Slots[0] = 32;
	Uniform->MaterialBlend = {Pure, Pure, Pure, Other, Other, Other};
	TestTrue(TEXT("A draw with one referenced full-weight slot publishes"), Terrain->SetMesh(Uniform));
	TestEqual(TEXT("Unused vertices and zero weights do not disqualify the draw"), Terrain->GetMaterial(0), Single);
	const int32 SlotIndex = FVoxelLandTerrainMaterial::SingleSurfaceSlotIndex;
	const TArray<float>& PrimitiveData = Terrain->GetCustomPrimitiveData().Data;
	if (TestTrue(TEXT("The runtime slot is written to primitive data"), PrimitiveData.IsValidIndex(SlotIndex)))
	{
		TestEqual(TEXT("The single-surface draw uses slot 127"), PrimitiveData[SlotIndex], 127.0f);
	}

	auto UniformCurtain = MakeShared<FVoxelLandMeshData, ESPMode::ThreadSafe>(*Uniform);
	UniformCurtain->Indices = {3, 4, 5};
	TestTrue(TEXT("A separate curtain draw publishes"), Curtain->SetMesh(UniformCurtain));
	TestEqual(TEXT("Separate slots share the same single-surface material"), Curtain->GetMaterial(0), Single);

	auto WithTransition = MakeShared<FVoxelLandMeshData, ESPMode::ThreadSafe>(*Uniform);
	WithTransition->Indices.Append({3, 4, 5});
	TestTrue(TEXT("The completed draw includes its transition triangle"), Terrain->SetMesh(WithTransition));
	TestEqual(TEXT("Different full-weight slots per triangle require the blend"), Terrain->GetMaterial(0), Blend);
	TestEqual(TEXT("Separate curtain eligibility stays independent"), Curtain->GetMaterial(0), Single);

	auto Mixed = MakeShared<FVoxelLandMeshData, ESPMode::ThreadSafe>(*Uniform);
	Mixed->MaterialBlend[1].Weights[0] = 200;
	Mixed->MaterialBlend[1].Weights[1] = 55;
	TestTrue(TEXT("A mixed triangle publishes"), Curtain->SetMesh(Mixed));
	TestEqual(TEXT("A second nonzero contribution requires the blend"), Curtain->GetMaterial(0), Blend);

	Terrain->SetTerrainMaterials(Blend, Single, 64);
	TestTrue(TEXT("The same uniform geometry can be republished"), Terrain->SetMesh(Uniform));
	TestEqual(TEXT("A slot outside the material pair range falls back to blend"), Terrain->GetMaterial(0), Blend);
	Terrain->SetMaterial(0, Blend);
	TestEqual(TEXT("An unpaired material stays on the blend path"), Terrain->GetMaterial(0), Blend);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandTerrainMaterialCreateMasterTest, "VoxelLand.Materials.CreateMaster",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandTerrainMaterialCreateMasterTest::RunTest(const FString& Parameters)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("VoxelLandCreateTerrainMaster")))
	{
		AddInfo(TEXT("Shared master creation requires -VoxelLandCreateTerrainMaster."));
		return true;
	}
	if (FVoxelLandTerrainMaterialBuilder::LoadSharedMaster())
	{
		AddInfo(TEXT("The shared terrain master material already exists."));
		return true;
	}

	UMaterial* Material = FVoxelLandTerrainMaterialBuilder::CreateSharedMaster();
	if (!TestNotNull(TEXT("Create shared terrain master material"), Material))
	{
		return false;
	}

	UPackage* Package = Material->GetOutermost();
	const FString Filename =
		FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	const FString Directory = FPaths::GetPath(Filename);
	if (!IFileManager::Get().DirectoryExists(*Directory) && !IFileManager::Get().MakeDirectory(*Directory, true))
	{
		AddError(FString::Printf(TEXT("Cannot create shared material directory %s."), *Directory));
		return false;
	}

	FAssetRegistryModule::AssetCreated(Material);
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	return TestTrue(TEXT("Persist shared master and its neutral array defaults"),
		UPackage::SavePackage(Package, Material, *Filename, SaveArgs));
}

#endif
