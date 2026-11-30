#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"

#if WITH_EDITOR
#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Assets/Materials/VoxelLandSurfaceSourceTextures.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialInstanceConstant.h"

#define LOCTEXT_NAMESPACE "VoxelLandSurfaceSources"

class FVoxelLandSurfaceMaterialSources final
{
public:
	static FVoxelLandSurfaceChannelSpec GetChannelSpec(const UTexture2D& Texture)
	{
		FVoxelLandSurfaceChannelSpec Spec;
		const int64 Width = Texture.Source.GetSizeX();
		const int64 Height = Texture.Source.GetSizeY();
		if (Width > 0 && Height > 0 && Width <= FVoxelLandSurfaceBakeSpec::MaxExtent
			&& Height <= FVoxelLandSurfaceBakeSpec::MaxExtent && Texture.Source.GetFormat() == TSF_BGRA8
			&& Texture.Source.GetNumBlocks() == 1 && Texture.Source.GetNumLayers() == 1
			&& Texture.Source.GetNumSlices() == 1 && Texture.Source.GetNumMips() == 1
			&& !Texture.VirtualTextureStreaming)
		{
			Spec.Size = FIntPoint(static_cast<int32>(Width), static_cast<int32>(Height));
		}
		Spec.MipGenSettings = Texture.MipGenSettings;
		return Spec;
	}

	static bool IsSourceExtent(const FIntPoint Size)
	{
		return Size.X > 0 && Size.Y > 0 && Size.X <= FVoxelLandSurfaceBakeSpec::MaxExtent
			&& Size.Y <= FVoxelLandSurfaceBakeSpec::MaxExtent && FMath::IsPowerOfTwo(Size.X)
			&& FMath::IsPowerOfTwo(Size.Y);
	}

	static bool HasTextures(const FVoxelLandSurfaceSourceTextures& Textures)
	{
		return HasSource(Textures.BaseColor) && HasSource(Textures.Normal) && HasSource(Textures.ORMH);
	}

	static void AppendChannel(FString& Key, const FVoxelLandSurfaceChannelSpec& Channel)
	{
		Key.Appendf(TEXT("/%d/%d/%d"), Channel.Size.X, Channel.Size.Y, static_cast<int32>(Channel.MipGenSettings));
	}

	static void AppendTexture(FString& Key, const UTexture2D& Texture, bool bIncludeAssetState)
	{
		Key.Appendf(TEXT("/%s/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d"), *Texture.Source.GetId().ToString(),
			static_cast<int32>(Texture.Source.GetSizeX()), static_cast<int32>(Texture.Source.GetSizeY()),
			static_cast<int32>(Texture.SRGB), static_cast<int32>(Texture.AddressX),
			static_cast<int32>(Texture.AddressY), static_cast<int32>(Texture.MipGenSettings),
			static_cast<int32>(Texture.CompressionSettings), static_cast<int32>(Texture.bFlipGreenChannel),
			static_cast<int32>(Texture.CompressionForceAlpha), static_cast<int32>(Texture.VirtualTextureStreaming),
			static_cast<int32>(Texture.CompressionNoAlpha));
		if (bIncludeAssetState)
		{
			Key.Appendf(TEXT("/%s/%s/%d/%d"), *Texture.GetPathName(), *Texture.GetLightingGuid().ToString(),
				static_cast<int32>(Texture.Filter), Texture.LODBias);
		}
	}

	static bool AppendMaterialState(FString& Key, const UMaterialInterface* Material)
	{
		constexpr int32 MaxParentDepth = 32;
		TSet<const UMaterialInterface*> Parents;
		for (const UMaterialInterface* Entry = Material; IsValid(Entry);)
		{
			if (Parents.Contains(Entry) || Parents.Num() >= MaxParentDepth)
			{
				return false;
			}
			Parents.Add(Entry);
			if (const UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Entry))
			{
				Key.Appendf(TEXT("/%s/%08x/%s"), *Entry->GetPathName(), Entry->ComputeAllStateCRC(),
					*Instance->ParameterStateId.ToString());
				Entry = Instance->Parent;
				continue;
			}
			if (Cast<UMaterial>(Entry))
			{
				Key.Appendf(TEXT("/%s/%08x"), *Entry->GetPathName(), Entry->ComputeAllStateCRC());
				return true;
			}
			return false;
		}
		return false;
	}

	static bool AppendDependencies(FString& Key, const UMaterialInterface& Material)
	{
		TArray<UMaterialFunctionInterface*> Functions;
		Material.GetDependentFunctions(Functions);
		TSet<const UTexture*> Textures;
		Material.GetReferencedTexturesAndOverrides(Textures);
		constexpr int32 MaxDependencies = 1024;
		if (Functions.Num() > MaxDependencies || Textures.Num() > MaxDependencies)
		{
			return false;
		}

		TArray<FString> Entries;
		Entries.Reserve(Functions.Num() + Textures.Num());
		for (const UMaterialFunctionInterface* Function : Functions)
		{
			if (!IsValid(Function))
			{
				return false;
			}
			Entries.Add(FString::Printf(TEXT("/%s/%s"), *Function->GetPathName(), *Function->StateId.ToString()));
		}
		for (const UTexture* Texture : Textures)
		{
			if (!IsValid(Texture))
			{
				return false;
			}
			FString& Entry = Entries.AddDefaulted_GetRef();
			if (const UTexture2D* Texture2D = Cast<UTexture2D>(Texture))
			{
				AppendTexture(Entry, *Texture2D, true);
			}
			else
			{
				Entry =
					FString::Printf(TEXT("/%s/%s"), *Texture->GetPathName(), *Texture->GetLightingGuid().ToString());
			}
		}
		Entries.Sort();
		for (const FString& Entry : Entries)
		{
			Key.Appendf(TEXT("/%d%s"), Entry.Len(), *Entry);
		}
		return true;
	}

private:
	static bool HasSource(const UTexture2D* Texture) { return IsValid(Texture) && Texture->Source.IsValid(); }
};

bool UVoxelLandSurfaceMaterial::ResolveSourceTextures(
	FVoxelLandSurfaceSourceTextures& Out, FText& Error, const bool bRequireCurrent) const
{
	Error = FText::GetEmpty();
	if (SourceMode == EVoxelLandSurfaceSourceMode::Textures)
	{
		Out = {BaseColor, Normal, ORMH};
		return true;
	}
	const FVoxelLandSurfaceSourceTextures Captured{
		GeneratedSurface.BaseColor, GeneratedSurface.Normal, GeneratedSurface.ORMH};
	if (SourceMode != EVoxelLandSurfaceSourceMode::UnrealMaterial
		|| !FVoxelLandSurfaceMaterialSources::HasTextures(Captured))
	{
		Error =
			LOCTEXT("NoSurfaceBake", "Choose a supported source and run Bake Surface to generate all three textures.");
		return false;
	}
	if (bRequireCurrent && !IsGeneratedSurfaceCurrent(Error))
	{
		return false;
	}
	Out = Captured;
	return true;
}

bool UVoxelLandSurfaceMaterial::ResolveBakeSpec(FVoxelLandSurfaceBakeSpec& Out, FText& Error) const
{
	Error = FText::GetEmpty();
	FVoxelLandSurfaceBakeSpec Spec;
	Spec.BaseColor.Size = Spec.Normal.Size = Spec.ORMH.Size = MaterialRecipe.Resolution;
	if (!MaterialRecipe.TargetPalette.IsNull())
	{
		const UVoxelLandMaterialPalette* Target = MaterialRecipe.TargetPalette.LoadSynchronous();
		if (!IsValid(Target))
		{
			Error = LOCTEXT("MissingPalette", "Load the target palette or clear the target palette selection.");
			return false;
		}
		if (!Target->Surfaces.IsEmpty() && Target->Surfaces[0] != this)
		{
			const UVoxelLandSurfaceMaterial* Fallback = Target->Surfaces[0];
			FVoxelLandSurfaceSourceTextures Textures;
			FText FallbackError;
			if (!Fallback || !Fallback->ResolveSourceTextures(Textures, FallbackError, false)
				|| !FVoxelLandSurfaceMaterialSources::HasTextures(Textures))
			{
				Error = LOCTEXT("MissingFallback", "Author or bake slot zero of the target palette first.");
				return false;
			}
			Spec.BaseColor = FVoxelLandSurfaceMaterialSources::GetChannelSpec(*Textures.BaseColor);
			Spec.Normal = FVoxelLandSurfaceMaterialSources::GetChannelSpec(*Textures.Normal);
			Spec.ORMH = FVoxelLandSurfaceMaterialSources::GetChannelSpec(*Textures.ORMH);
		}
	}
	if (!FVoxelLandSurfaceMaterialSources::IsSourceExtent(Spec.BaseColor.Size)
		|| !FVoxelLandSurfaceMaterialSources::IsSourceExtent(Spec.Normal.Size)
		|| !FVoxelLandSurfaceMaterialSources::IsSourceExtent(Spec.ORMH.Size))
	{
		Error = LOCTEXT("BadResolution", "Each channel requires power-of-two dimensions between 1 and 2048 pixels.");
		return false;
	}
	Out = Spec;
	return true;
}

bool UVoxelLandSurfaceMaterial::CaptureMaterialFingerprint(
	const FVoxelLandSurfaceBakeSpec& Spec, FGuid& Out, FText& Error) const
{
	Error = FText::GetEmpty();
	const UMaterialInterface* Material = MaterialRecipe.SourceMaterial.LoadSynchronous();
	FString Key = FString::Printf(TEXT("VoxelLandSurfaceBake/%d"), FVoxelLandSurfaceGeneratedBake::CurrentVersion);
	if (!FVoxelLandSurfaceMaterialSources::AppendMaterialState(Key, Material)
		|| !FVoxelLandSurfaceMaterialSources::AppendDependencies(Key, *Material))
	{
		Error = LOCTEXT(
			"MissingMaterialState", "The Unreal material, parent chain, or dependency state could not be resolved.");
		return false;
	}

	FVoxelLandSurfaceMaterialSources::AppendChannel(Key, Spec.BaseColor);
	FVoxelLandSurfaceMaterialSources::AppendChannel(Key, Spec.Normal);
	FVoxelLandSurfaceMaterialSources::AppendChannel(Key, Spec.ORMH);
	Key.Appendf(TEXT("/%s/%d/%d"), *MaterialRecipe.TargetPalette.ToString(),
		static_cast<int32>(MaterialRecipe.HeightMode), static_cast<int32>(bAllowOpaqueBlendHeight));
	if (MaterialRecipe.HeightMode == EVoxelLandSurfaceHeightMode::Texture)
	{
		const UTexture2D* Height = MaterialRecipe.HeightTexture.LoadSynchronous();
		if (!IsValid(Height) || !Height->Source.IsValid())
		{
			Error = LOCTEXT("MissingHeightSource", "Select a readable linear height texture.");
			return false;
		}
		FVoxelLandSurfaceMaterialSources::AppendTexture(Key, *Height, true);
	}
	else
	{
		Key.Appendf(TEXT("/%.9g"), static_cast<double>(MaterialRecipe.ConstantHeight));
	}
	Out = FGuid::NewDeterministicGuid(Key);
	return true;
}

FGuid UVoxelLandSurfaceMaterial::GetOutputFingerprint(const FVoxelLandSurfaceSourceTextures& Textures)
{
	if (!FVoxelLandSurfaceMaterialSources::HasTextures(Textures))
	{
		return FGuid();
	}
	FString Key(TEXT("VoxelLandSurfacePixels/"));
	FVoxelLandSurfaceMaterialSources::AppendTexture(Key, *Textures.BaseColor, false);
	FVoxelLandSurfaceMaterialSources::AppendTexture(Key, *Textures.Normal, false);
	FVoxelLandSurfaceMaterialSources::AppendTexture(Key, *Textures.ORMH, false);
	return FGuid::NewDeterministicGuid(Key);
}

bool UVoxelLandSurfaceMaterial::IsGeneratedSurfaceCurrent(FText& Error) const
{
	Error = FText::GetEmpty();
	const FVoxelLandSurfaceSourceTextures Textures{
		GeneratedSurface.BaseColor, GeneratedSurface.Normal, GeneratedSurface.ORMH};
	FVoxelLandSurfaceBakeSpec Spec;
	FGuid Fingerprint;
	if (GeneratedSurface.Version == FVoxelLandSurfaceGeneratedBake::CurrentVersion
		&& GeneratedSurface.InputFingerprint.IsValid() && GeneratedSurface.OutputFingerprint.IsValid()
		&& !GeneratedSurface.CaptureProfile.IsNone() && ResolveBakeSpec(Spec, Error)
		&& CaptureMaterialFingerprint(Spec, Fingerprint, Error) && Spec == GeneratedSurface.Spec
		&& Fingerprint == GeneratedSurface.InputFingerprint
		&& GetOutputFingerprint(Textures) == GeneratedSurface.OutputFingerprint)
	{
		Error = FText::GetEmpty();
		return true;
	}
	Error = FText::Format(LOCTEXT("StaleSurface", "{0} needs Bake Surface before Bake Palette. {1}"),
		FText::FromString(GetName()), Error);
	return false;
}

#undef LOCTEXT_NAMESPACE
#endif
