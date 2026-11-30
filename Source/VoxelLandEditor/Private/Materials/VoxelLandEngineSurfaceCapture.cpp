#include "Materials/VoxelLandEngineSurfaceCapture.h"
#include "Materials/VoxelLandSurfaceBakeValidation.h"
#include "Materials/VoxelLandSurfaceCaptureOutput.h"
#include "IMaterialBakingModule.h"
#include "MaterialBakingStructures.h"
#include "MaterialShared.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialAttributeDefinitionMap.h"
#include "Misc/App.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Modules/ModuleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHI.h"

#define LOCTEXT_NAMESPACE "VoxelLandEngineSurfaceCapture"

class FVoxelLandSurfaceCaptureDiagnostics final : public FOutputDevice
{
public:
	FVoxelLandSurfaceCaptureDiagnostics()
	{
		if (GLog)
		{
			GLog->AddOutputDevice(this);
		}
	}

	virtual ~FVoxelLandSurfaceCaptureDiagnostics() override
	{
		if (GLog)
		{
			GLog->RemoveOutputDevice(this);
		}
	}

	virtual bool CanBeUsedOnAnyThread() const override { return true; }

	virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		if ((Category == TEXT("LogShaderCompilers") || Category == TEXT("LogMaterial")
				|| Category == TEXT("LogMaterialBaking") || Category == TEXT("LogMaterialUtilities"))
			&& (Verbosity <= ELogVerbosity::Error
				|| (Verbosity == ELogVerbosity::Warning
					&& (FCString::Strifind(Message, TEXT("failed")) || FCString::Strifind(Message, TEXT("fallback"))
						|| FCString::Strifind(Message, TEXT("error"))))))
		{
			bHasErrors.Store(true);
		}
	}

	TAtomic<bool> bHasErrors{false};
};

FName FVoxelLandEngineSurfaceCapture::GetProfile() const
{
	return FName(TEXT("UE57_D3D12_SM6_UV0Quad"));
}

bool FVoxelLandEngineSurfaceCapture::Capture(const FVoxelLandSurfaceBakeValidation& Input,
	FVoxelLandSurfaceCaptureOutput& Out, TFunctionRef<bool()> IsCancelled, FText& Error)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_BakeUnrealMaterialProperties);
	if (!FApp::CanEverRender() || GUsingNullRHI || !GIsRHIInitialized || GMaxRHIShaderPlatform != SP_PCD3D_SM6)
	{
		Error = LOCTEXT("RendererRequired", "Bake Surface requires the UE 5.7 editor with D3D12 SM6 rendering.");
		return false;
	}
	if (IsCancelled())
	{
		Error = LOCTEXT("Cancelled", "Surface bake was cancelled.");
		return false;
	}

	FMaterialResource* Source = Input.Material->GetMaterialResource(GMaxRHIShaderPlatform);
	if (Source && !Source->GetCompileErrors().IsEmpty())
	{
		Error = FText::Format(LOCTEXT("SourceCompileFailed", "{0} failed to compile: {1}"),
			FText::FromString(Input.Material->GetPathName()), FText::FromString(Source->GetCompileErrors()[0]));
		return false;
	}
	if (!Source || !Source->IsCompilationFinished() || !Source->GetGameThreadShaderMap()
		|| !Source->IsGameThreadShaderMapComplete())
	{
		Input.Material->CacheShaders(EMaterialShaderPrecompileMode::Default);
		Error = LOCTEXT("SourceCompiling",
			"The source material shader is unavailable or compiling. Apply it in the Material Editor and retry after compilation.");
		return false;
	}

	TArray<UTexture*> SourceTextures;
	Input.Material->GetUsedTextures(SourceTextures);
	for (const UTexture* Texture : SourceTextures)
	{
		if (IsValid(Texture) && (Texture->IsDefaultTexture() || !Texture->GetResource()))
		{
			Error = FText::Format(
				LOCTEXT("TextureCompiling",
					"{0} has no finished texture resource yet. Retry when texture compilation completes."),
				FText::FromString(Texture->GetPathName()));
			return false;
		}
	}

	IMaterialBakingModule* Module = FModuleManager::LoadModulePtr<IMaterialBakingModule>(TEXT("MaterialBaking"));
	if (!Module)
	{
		Error = LOCTEXT("MissingBackend", "The editor MaterialBaking module could not be loaded.");
		return false;
	}
	FMaterialData Settings;
	Settings.Material = Input.Material;
	Settings.bPerformBorderSmear = false;
	Settings.bPerformShrinking = false;
	Settings.BackgroundColor = FColor(255, 0, 255, 23);
	FMeshData Quad;
	struct FProperty
	{
		EVoxelLandSurfaceCaptureChannels Channel;
		EMaterialProperty Property;
		FIntPoint Size;
		FVoxelLandSurfaceCaptureImage* Image;
	};
	const FProperty Properties[] = {
		{EVoxelLandSurfaceCaptureChannels::BaseColor, MP_BaseColor, Input.Spec.BaseColor.Size, &Out.BaseColor},
		{EVoxelLandSurfaceCaptureChannels::Normal, MP_Normal, Input.Spec.Normal.Size, &Out.Normal},
		{EVoxelLandSurfaceCaptureChannels::Occlusion, MP_AmbientOcclusion, Input.Spec.ORMH.Size, &Out.Occlusion},
		{EVoxelLandSurfaceCaptureChannels::Roughness, MP_Roughness, Input.Spec.ORMH.Size, &Out.Roughness},
		{EVoxelLandSurfaceCaptureChannels::Metallic, MP_Metallic, Input.Spec.ORMH.Size, &Out.Metallic}};

	// One property per synchronous call keeps the engine's transient render/readback allocations bounded
	// and allows cancellation between shader exports.
	for (const FProperty& Property : Properties)
	{
		if (!EnumHasAnyFlags(Input.Channels, Property.Channel))
		{
			continue;
		}
		if (IsCancelled())
		{
			Error = LOCTEXT("Cancelled", "Surface bake was cancelled.");
			return false;
		}
		Settings.PropertySizes.Reset();
		Settings.PropertySizes.Add(Property.Property, Property.Size);
		FBakeOutput Result;
		{
			const FVoxelLandSurfaceCaptureDiagnostics Diagnostics;
			Module->BakeMaterials(TArray<FMaterialData*>{&Settings}, TArray<FMeshData*>{&Quad}, Result);
			if (Diagnostics.bHasErrors.Load())
			{
				Error = FText::Format(
					LOCTEXT("ExportFailed",
						"{0} failed during export. Inspect the material shader errors in the Output Log."),
					FText::FromString(FMaterialAttributeDefinitionMap::GetAttributeName(Property.Property)));
				return false;
			}
		}
		const FIntPoint* Size = Result.PropertySizes.Find(Property.Property);
		TArray<FColor>* Pixels = Result.PropertyData.Find(Property.Property);
		const bool* bIsLinear = Result.PropertyIsLinearColor.Find(Property.Property);
		if (!Size || *Size != Property.Size || !Pixels || Pixels->Num() != Property.Size.X * Property.Size.Y
			|| !bIsLinear || Pixels->Contains(Settings.BackgroundColor))
		{
			Error = FText::Format(LOCTEXT("BadReadback", "{0} returned incomplete pixels or uncovered texels."),
				FText::FromString(FMaterialAttributeDefinitionMap::GetAttributeName(Property.Property)));
			return false;
		}
		Property.Image->Size = *Size;
		Property.Image->Pixels = MoveTemp(*Pixels);
		Property.Image->bIsLinear = *bIsLinear;
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
