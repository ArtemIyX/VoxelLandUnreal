#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "DynamicRHI.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/VoxelLandMaterialPaletteBaker.h"
#include "Materials/VoxelLandSurfaceMaterialBaker.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "PackageTools.h"
#include "RHI.h"
#include "RenderingThread.h"
#include "TextureCompiler.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace VoxelLandSurfaceBakeRenderTests
{
constexpr int32 Size = 8;
const FName BlueName(TEXT("Blue"));
const FName RoughnessName(TEXT("Roughness"));
const FName OcclusionName(TEXT("OcclusionTexture"));
const FName MetalSwitchName(TEXT("UseHighMetal"));

template <class TExpression> TExpression* Add(UMaterial& Material)
{
	TExpression* Expression = NewObject<TExpression>(&Material);
	Expression->Material = &Material;
	Material.GetExpressionCollection().AddExpression(Expression);
	return Expression;
}

UMaterialExpressionConstant* Constant(UMaterial& Material, float Value)
{
	UMaterialExpressionConstant* Node = Add<UMaterialExpressionConstant>(Material);
	Node->R = Value;
	return Node;
}

UTexture2D* MakeLinearTexture(UPackage& Package, const TCHAR* Name, uint8 Red)
{
	UTexture2D* Texture = NewObject<UTexture2D>(&Package, FName(Name), RF_Public | RF_Standalone);
	const FColor Pixels[] = {FColor(Red, 0, 0), FColor(Red, 0, 0), FColor(Red, 0, 0), FColor(Red, 0, 0)};
	Texture->Source.Init(2, 2, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels));
	Texture->SRGB = false;
	Texture->MipGenSettings = TMGS_NoMipmaps;
	Texture->CompressionSettings = TC_VectorDisplacementmap;
	Texture->AddressX = Texture->AddressY = TA_Wrap;
	Texture->PostEditChange();
	return Texture;
}

UMaterialInstanceConstant* MakeMaterialFixture(UPackage& Package)
{
	UTexture2D* BaseOcclusion = MakeLinearTexture(Package, TEXT("T_BaseOcclusion"), 192);
	UTexture2D* OverrideOcclusion = MakeLinearTexture(Package, TEXT("T_OverrideOcclusion"), 51);
	UMaterial* Material = NewObject<UMaterial>(&Package, TEXT("M_FixedUV"), RF_Public | RF_Standalone);
	UMaterialEditorOnlyData& Data = *Material->GetEditorOnlyData();
	UMaterialExpressionTextureCoordinate* UV = Add<UMaterialExpressionTextureCoordinate>(*Material);
	UMaterialExpressionVectorParameter* Blue = Add<UMaterialExpressionVectorParameter>(*Material);
	Blue->ParameterName = BlueName;
	Blue->DefaultValue = FLinearColor(0.25f, 0.1f, 0.2f);
	UMaterialExpressionAppendVector* Color = Add<UMaterialExpressionAppendVector>(*Material);
	Color->A.Connect(0, UV);
	Color->B.Connect(1, Blue);
	Data.BaseColor.Connect(0, Color);

	UMaterialExpressionConstant3Vector* Normal = Add<UMaterialExpressionConstant3Vector>(*Material);
	Normal->Constant = FLinearColor(0.36f, -0.48f, 0.8f);
	Data.Normal.Connect(0, Normal);

	UMaterialExpressionScalarParameter* Roughness = Add<UMaterialExpressionScalarParameter>(*Material);
	Roughness->ParameterName = RoughnessName;
	Roughness->DefaultValue = 0.25f;
	Data.Roughness.Connect(0, Roughness);

	UMaterialExpressionTextureSampleParameter2D* Occlusion =
		Add<UMaterialExpressionTextureSampleParameter2D>(*Material);
	Occlusion->ParameterName = OcclusionName;
	Occlusion->Texture = BaseOcclusion;
	Occlusion->SamplerType = SAMPLERTYPE_LinearColor;
	Occlusion->Coordinates.Connect(0, UV);
	Data.AmbientOcclusion.Connect(1, Occlusion);

	UMaterialExpressionStaticSwitchParameter* Metallic = Add<UMaterialExpressionStaticSwitchParameter>(*Material);
	Metallic->ParameterName = MetalSwitchName;
	Metallic->DefaultValue = false;
	Metallic->A.Connect(0, Constant(*Material, 0.625f));
	Metallic->B.Connect(0, Constant(*Material, 0.125f));
	Data.Metallic.Connect(0, Metallic);
	Material->PostEditChange();

	UMaterialInstanceConstant* Instance =
		NewObject<UMaterialInstanceConstant>(&Package, TEXT("MI_FixedUV"), RF_Public | RF_Standalone);
	Instance->SetParentEditorOnly(Material);
	Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(RoughnessName), 0.75f);
	Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(BlueName), FLinearColor(0.75f, 0.1f, 0.2f));
	Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(OcclusionName), OverrideOcclusion);
	Instance->SetStaticSwitchParameterValueEditorOnly(FMaterialParameterInfo(MetalSwitchName), true);
	Instance->UpdateStaticPermutation();
	Instance->PostEditChange();
	return Instance;
}

bool UnloadFixture(UPackage& Fixture, bool bAllowDirty, FText& Error)
{
	UPackageTools::FUnloadPackageParams Parameters(TArray<UPackage*>{&Fixture});
	Parameters.bUnloadDirtyPackages = bAllowDirty;
	Parameters.bResetTransBuffer = false;
	const bool bUnloaded = UPackageTools::UnloadPackages(Parameters);
	Error = Parameters.OutErrorMessage;
	return bUnloaded;
}

bool FinishFixtureResources(FAutomationTestBase& Test, UMaterialInstanceConstant& Instance)
{
	UMaterialInterface* Materials[] = {Instance.Parent.Get(), &Instance};
	TSet<const UTexture*> Dependencies;
	for (UMaterialInterface* Material : Materials)
	{
		if (!Test.TestNotNull(TEXT("The fixture has a source material"), Material))
		{
			return false;
		}
		Material->GetReferencedTexturesAndOverrides(Dependencies);
		FMaterialResource* Resource = Material->GetMaterialResource(GMaxRHIShaderPlatform);
		if (!Resource)
		{
			Material->CacheShaders(EMaterialShaderPrecompileMode::Default);
			Resource = Material->GetMaterialResource(GMaxRHIShaderPlatform);
		}
		if (!Test.TestNotNull(TEXT("The source has an active platform material resource"), Resource))
		{
			return false;
		}
		Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::High);
		Resource->FinishCompilation();
		if (!Test.TestTrue(TEXT("The source shader map is ready for property capture"),
				Resource->IsCompilationFinished() && Resource->GetGameThreadShaderMap()
					&& Resource->IsGameThreadShaderMapComplete() && Resource->GetCompileErrors().IsEmpty()))
		{
			for (const FString& Error : Resource->GetCompileErrors())
			{
				Test.AddError(Error);
			}
			return false;
		}
	}
	TArray<UTexture*> Textures;
	for (const UTexture* Texture : Dependencies)
	{
		Textures.Add(const_cast<UTexture*>(Texture));
	}
	FTextureCompilingManager::Get().FinishCompilation(Textures);
	for (UTexture* Texture : Textures)
	{
		Texture->WaitForPendingInitOrStreaming();
	}
	FlushRenderingCommands();
	return true;
}

UVoxelLandSurfaceMaterial* MakeSurface(UMaterialInterface& Material)
{
	UVoxelLandSurfaceMaterial* Result = NewObject<UVoxelLandSurfaceMaterial>();
	Result->SourceMode = EVoxelLandSurfaceSourceMode::UnrealMaterial;
	Result->MaterialRecipe.SourceMaterial = &Material;
	Result->MaterialRecipe.Resolution = FIntPoint(Size, Size);
	Result->MaterialRecipe.ConstantHeight = 0.375f;
	return Result;
}

bool SaveCookFixture(FAutomationTestBase& Test, FText& Error)
{
	const FString PackageName(TEXT("/Game/__M18Verification/DA_BakedPalette"));
	const FString Filename =
		FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	const FString SourcePackageName(TEXT("/Game/__M18Verification/SourceFixture"));
	const FString SourceFilename =
		FPackageName::LongPackageNameToFilename(SourcePackageName, FPackageName::GetAssetPackageExtension());
	IFileManager& Files = IFileManager::Get();
	if (FindPackage(nullptr, *PackageName) || Files.FileExists(*Filename) || FindPackage(nullptr, *SourcePackageName)
		|| Files.FileExists(*SourceFilename))
	{
		Error = FText::FromString(TEXT("M18 cook fixture already exists. Use a fresh verification workspace."));
		return false;
	}
	if (!Files.MakeDirectory(*FPaths::GetPath(Filename), true))
	{
		Error = FText::FromString(TEXT("Could not make the M18 verification content directory."));
		return false;
	}

	FSavePackageArgs Save;
	Save.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage* SourcePackage = CreatePackage(*SourcePackageName);
	UMaterialInstanceConstant* Source = MakeMaterialFixture(*SourcePackage);
	if (!FinishFixtureResources(Test, *Source) || !UPackage::SavePackage(SourcePackage, Source, *SourceFilename, Save))
	{
		Error = FText::FromString(TEXT("Could not prepare the editor-only M18 source fixture."));
		return false;
	}

	UPackage* Package = CreatePackage(*PackageName);
	UVoxelLandMaterialPalette* Palette =
		NewObject<UVoxelLandMaterialPalette>(Package, TEXT("DA_BakedPalette"), RF_Public | RF_Standalone);
	UVoxelLandSurfaceMaterial* BakedSurface = NewObject<UVoxelLandSurfaceMaterial>(Palette);
	BakedSurface->SourceMode = EVoxelLandSurfaceSourceMode::UnrealMaterial;
	BakedSurface->MaterialRecipe.SourceMaterial = Source;
	BakedSurface->MaterialRecipe.ConstantHeight = 0.375f;
	Palette->Surfaces.Add(BakedSurface);
	if (!FVoxelLandSurfaceMaterialBaker::Bake(*BakedSurface, Error)
		|| !FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error))
	{
		return false;
	}

	if (!UPackage::SavePackage(Package, Palette, *Filename, Save))
	{
		Error = FText::FromString(TEXT("Could not save the M18 verification palette."));
		return false;
	}
	return true;
}

bool Read(UTexture2D* Texture, TArray<FColor>& Pixels)
{
	if (!Texture || Texture->Source.GetSizeX() != Size || Texture->Source.GetSizeY() != Size
		|| Texture->Source.GetFormat() != TSF_BGRA8)
	{
		return false;
	}
	const FTextureSource::FMipLock Mip(FTextureSource::ELockState::ReadOnly, &Texture->Source, 0);
	if (!Mip.IsValid())
	{
		return false;
	}
	Pixels.Append(static_cast<const FColor*>(Mip.GetRawData()), Size * Size);
	return true;
}

bool Near(uint8 Actual, int32 Expected, int32 Tolerance = 3)
{
	return FMath::Abs(int32(Actual) - Expected) <= Tolerance;
}

bool NearColor(FColor Actual, FColor Expected)
{
	return Near(Actual.R, Expected.R) && Near(Actual.G, Expected.G) && Near(Actual.B, Expected.B)
		&& Near(Actual.A, Expected.A, 1);
}

FColor ExpectedColor(int32 X, int32 Y, float Blue)
{
	return FLinearColor((X + 0.5f) / Size, (Y + 0.5f) / Size, Blue).ToFColorSRGB();
}

bool CheckCaptured(FAutomationTestBase& Test, const FVoxelLandSurfaceGeneratedBake& Bake, bool bOverride)
{
	TArray<FColor> Base;
	TArray<FColor> Normal;
	TArray<FColor> ORMH;
	if (!Test.TestTrue(TEXT("Read all three real fixed-UV capture source mips"),
			Read(Bake.BaseColor, Base) && Read(Bake.Normal, Normal) && Read(Bake.ORMH, ORMH)))
	{
		return false;
	}
	const FColor ExpectedORMH = bOverride ? FColor(51, 191, 159, 96) : FColor(192, 64, 32, 96);
	const float Blue = bOverride ? 0.75f : 0.25f;
	const FIntPoint Samples[] = {FIntPoint(1, 1), FIntPoint(6, 1), FIntPoint(1, 6), FIntPoint(6, 6)};
	for (const FIntPoint& P : Samples)
	{
		const int32 Index = P.X + P.Y * Size;
		const FColor ExpectedBase = ExpectedColor(P.X, P.Y, Blue);
		Test.TestTrue(
			FString::Printf(TEXT("UV0 texel center (%d,%d) and vector channel are correctly oriented: %s expected %s"),
				P.X, P.Y, *Base[Index].ToString(), *ExpectedBase.ToString()),
			NearColor(Base[Index], ExpectedBase));
		Test.TestTrue(
			FString::Printf(TEXT("Tangent axes and sign agree at (%d,%d): %s"), P.X, P.Y, *Normal[Index].ToString()),
			NearColor(Normal[Index], FColor(173, 66, 230, 255)));
		Test.TestTrue(FString::Printf(TEXT("Scalar, texture, static branch and height agree: %s expected %s"),
						  *ORMH[Index].ToString(), *ExpectedORMH.ToString()),
			NearColor(ORMH[Index], ExpectedORMH));
	}
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSurfaceBakeD3D12Test, "VoxelLand.Materials.SurfaceBake.D3D12",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandSurfaceBakeD3D12Test::RunTest(const FString&)
{
	using namespace VoxelLandSurfaceBakeRenderTests;
	if (GUsingNullRHI || !FApp::CanEverRender() || !GIsRHIInitialized || !GDynamicRHI
		|| GDynamicRHI->GetInterfaceType() != ERHIInterfaceType::D3D12 || GMaxRHIShaderPlatform != SP_PCD3D_SM6)
	{
		AddInfo(
			TEXT("Skipped fixed-UV capture. Run the rendered editor with D3D12 and the PCD3D_SM6 shader platform."));
		return true;
	}

	const FString Unique = TEXT("VoxelLandSurfaceCapture_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Root = TEXT("/") + Unique + TEXT("/");
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Unique) + TEXT("/");
	const FString PackageName = Root + TEXT("Fixture");
	const FString Filename = Directory / TEXT("Fixture.uasset");
	IFileManager& Files = IFileManager::Get();
	if (!TestTrue(TEXT("Create isolated scratch directory for material instance round-trip"),
			Files.MakeDirectory(*Directory, true)))
	{
		return false;
	}
	FPackageName::RegisterMountPoint(Root, Directory);
	ON_SCOPE_EXIT
	{
		// Resolve by name because the original package can have been unloaded and reloaded.
		if (UPackage* Loaded = FindPackage(nullptr, *PackageName))
		{
			FText CleanupError;
			if (!UnloadFixture(*Loaded, true, CleanupError) || FindPackage(nullptr, *PackageName))
			{
				AddError(FString::Printf(
					TEXT("Scratch package remains loaded at %s. %s"), *PackageName, *CleanupError.ToString()));
				return;
			}
		}
		FPackageName::UnRegisterMountPoint(Root, Directory);
		for (const TCHAR* Leaf :
			{TEXT("Fixture.uasset"), TEXT("Fixture.uexp"), TEXT("Fixture.ubulk"), TEXT("Fixture.uptnl")})
		{
			const FString Path = Directory / Leaf;
			if (Files.FileExists(*Path) && !Files.Delete(*Path))
			{
				AddError(FString::Printf(TEXT("Could not clean up scratch fixture file %s."), *Path));
			}
		}
		if (!Files.DeleteDirectory(*Directory, false, false))
		{
			AddError(FString::Printf(TEXT("Could not remove scratch fixture directory %s."), *Directory));
		}
	};
	UPackage* Fixture = CreatePackage(*PackageName);
	UMaterialInstanceConstant* SavedInstance = MakeMaterialFixture(*Fixture);
	FSavePackageArgs Save;
	Save.TopLevelFlags = RF_Public | RF_Standalone;
	if (!TestTrue(TEXT("Save parent and overridden Material Instance in scratch package"),
			UPackage::SavePackage(Fixture, SavedInstance, *Filename, Save)))
	{
		return false;
	}
	if (!FinishFixtureResources(*this, *SavedInstance))
	{
		return false;
	}
	FText UnloadError;
	if (!TestTrue(TEXT("Unload saved fixture before checking serialized parameters"),
			UnloadFixture(*Fixture, false, UnloadError) && !FindPackage(nullptr, *PackageName)))
	{
		AddError(UnloadError.ToString());
		return false;
	}
	UMaterialInstanceConstant* Instance =
		LoadObject<UMaterialInstanceConstant>(nullptr, *(PackageName + TEXT(".MI_FixedUV")));
	if (!TestNotNull(TEXT("Reload the saved material instance"), Instance)
		|| !TestNotNull(TEXT("The saved instance retains its parent"), Instance->Parent.Get()))
	{
		return false;
	}
	if (!FinishFixtureResources(*this, *Instance))
	{
		return false;
	}
	UMaterialInterface* Parent = Instance->Parent.Get();
	const FGuid InitialParameterState = Instance->ParameterStateId;
	const uint32 InitialInstanceState = Instance->ComputeAllStateCRC();
	const uint32 InitialParentState = Parent->ComputeAllStateCRC();

	UVoxelLandSurfaceMaterial* ParentSurface = MakeSurface(*Parent);
	UVoxelLandSurfaceMaterial* InstanceSurface = MakeSurface(*Instance);
	ON_SCOPE_EXIT
	{
		ParentSurface->MaterialRecipe.SourceMaterial.Reset();
		InstanceSurface->MaterialRecipe.SourceMaterial.Reset();
	};
	FText Error;
	if (!TestTrue(TEXT("Capture the saved parent through D3D12"),
			FVoxelLandSurfaceMaterialBaker::Bake(*ParentSurface, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	if (!CheckCaptured(*this, ParentSurface->GeneratedSurface, false)
		|| !TestTrue(TEXT("Capture the saved instance through D3D12"),
			FVoxelLandSurfaceMaterialBaker::Bake(*InstanceSurface, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	if (!CheckCaptured(*this, InstanceSurface->GeneratedSurface, true))
	{
		return false;
	}

	const FVoxelLandSurfaceGeneratedBake First = InstanceSurface->GeneratedSurface;
	TArray<FColor> FirstBase;
	TArray<FColor> FirstNormal;
	TArray<FColor> FirstORMH;
	if (!Read(First.BaseColor, FirstBase) || !Read(First.Normal, FirstNormal) || !Read(First.ORMH, FirstORMH)
		|| !TestTrue(TEXT("Repeat GPU bake on the same source material instance"),
			FVoxelLandSurfaceMaterialBaker::Bake(*InstanceSurface, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	const FVoxelLandSurfaceGeneratedBake& Repeated = InstanceSurface->GeneratedSurface;
	TArray<FColor> Base;
	TArray<FColor> Normal;
	TArray<FColor> ORMH;
	TestTrue(TEXT("Repeated fixed-UV readback is byte-identical and keeps the same capture profile/input identity"),
		Read(Repeated.BaseColor, Base) && Read(Repeated.Normal, Normal) && Read(Repeated.ORMH, ORMH)
			&& Base == FirstBase && Normal == FirstNormal && ORMH == FirstORMH && !Repeated.CaptureProfile.IsNone()
			&& Repeated.CaptureProfile == First.CaptureProfile && Repeated.InputFingerprint == First.InputFingerprint);
	TestTrue(TEXT("The bake never changes the saved Material Instance overrides or parent graph state"),
		Instance->ParameterStateId == InitialParameterState && Instance->ComputeAllStateCRC() == InitialInstanceState
			&& Parent->ComputeAllStateCRC() == InitialParentState);
	if (FParse::Param(FCommandLine::Get(), TEXT("VoxelLandM18CookFixture"))
		&& !TestTrue(
			TEXT("Bake and save a terrain palette to verify the ordinary game cook"), SaveCookFixture(*this, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	return true;
}

#endif
