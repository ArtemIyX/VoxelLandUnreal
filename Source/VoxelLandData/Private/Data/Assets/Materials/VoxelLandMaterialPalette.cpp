#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"

#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Materials/MaterialInterface.h"
#if WITH_EDITOR
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Data/Assets/Materials/VoxelLandSurfaceSourceTextures.h"
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "VoxelLandMaterialPalette"

class FVoxelLandPaletteValidation final
{
public:
	[[nodiscard]] static int32 GetSliceCount(const UTexture2DArray& Array)
	{
#if WITH_EDITORONLY_DATA
		if (Array.Source.IsValid())
		{
			return Array.Source.GetNumSlices();
		}
#endif
		return Array.GetArraySize();
	}

	[[nodiscard]] static bool IsMetadataValid(const UTexture2D* Texture)
	{
		if (!IsValid(Texture) || Texture->SRGB || !Texture->NeverStream || Texture->Filter != TF_Nearest
			|| Texture->AddressX != TA_Clamp || Texture->AddressY != TA_Clamp)
		{
			return false;
		}
#if WITH_EDITORONLY_DATA
		if (Texture->Source.IsValid())
		{
			return Texture->Source.GetSizeX() == FVoxelLandMaterialPaletteLimits::MaxSlots
				&& Texture->Source.GetSizeY() == FVoxelLandMaterialPaletteLimits::MetadataRows
				&& Texture->Source.GetFormat() == TSF_RGBA32F && Texture->Source.GetNumMips() == 1
				&& Texture->CompressionSettings == TC_HDR_F32 && Texture->MipGenSettings == TMGS_NoMipmaps
				&& !Texture->VirtualTextureStreaming;
		}
#endif
		return Texture->GetSizeX() == FVoxelLandMaterialPaletteLimits::MaxSlots
			&& Texture->GetSizeY() == FVoxelLandMaterialPaletteLimits::MetadataRows && Texture->GetNumMips() == 1
			&& Texture->GetPixelFormat() == PF_A32B32G32R32F;
	}

#if WITH_EDITOR
	[[nodiscard]] static bool AppendTextureFingerprint(FString& Key, const UTexture2D* Texture)
	{
		if (!Texture || !Texture->Source.IsValid())
		{
			return false;
		}
		Key += FString::Printf(TEXT("/%s/%d/%d/%d/%d/%d/%d/%d/%d"), *Texture->Source.GetId().ToString(),
			static_cast<int32>(Texture->SRGB), static_cast<int32>(Texture->AddressX),
			static_cast<int32>(Texture->AddressY), static_cast<int32>(Texture->MipGenSettings),
			static_cast<int32>(Texture->CompressionSettings), static_cast<int32>(Texture->CompressionNoAlpha),
			static_cast<int32>(Texture->bFlipGreenChannel), static_cast<int32>(Texture->VirtualTextureStreaming));
		return true;
	}
#endif
};

FGuid UVoxelLandMaterialPalette::MakeLayoutIdentity(const TConstArrayView<FVoxelLandMaterialPaletteSlot> Slots)
{
	FString Key(TEXT("VoxelLandMaterialPaletteSlots/"));
	for (const FVoxelLandMaterialPaletteSlot& Slot : Slots)
	{
		Key += Slot.SurfaceId.ToString(EGuidFormats::Digits);
	}
	return FGuid::NewDeterministicGuid(Key);
}

bool UVoxelLandMaterialPalette::ValidateBake(FText& OutError) const
{
	OutError = FText::GetEmpty();
	const bool bIsLegacy = BakeVersion == LegacyBakeVersion;
	const int32 SlotLimit = bIsLegacy ? FVoxelLandMaterialPaletteLimits::LegacySlots : MaxSlots;
	if ((!bIsLegacy && BakeVersion != CurrentBakeVersion) || BakedSlots.IsEmpty() || BakedSlots.Num() > SlotLimit
		|| !ShadingIdentity.IsValid())
	{
		OutError = FText::Format(LOCTEXT("InvalidManifest", "Palette {0} has no supported bake. Bake the palette."),
			FText::FromString(GetPathName()));
		return false;
	}

	TSet<FGuid> AssignedIds;
	for (int32 Index = 0; Index < BakedSlots.Num(); ++Index)
	{
		const FVoxelLandMaterialPaletteSlot& Slot = BakedSlots[Index];
		if (!Slot.IsValid() || AssignedIds.Contains(Slot.SurfaceId))
		{
			OutError =
				FText::Format(LOCTEXT("InvalidSlot",
								  "Palette {0} has invalid baked parameters or a duplicate surface ID in slot {1}."),
					FText::FromString(GetPathName()), FText::AsNumber(Index));
			return false;
		}
		AssignedIds.Add(Slot.SurfaceId);
	}
	const int32 SliceCount = BakedSlots.Num();
	if (LayoutIdentity != MakeLayoutIdentity(BakedSlots) || !MasterMaterial || !BaseColorArray || !NormalArray
		|| !ORMHArray || FVoxelLandPaletteValidation::GetSliceCount(*BaseColorArray) != SliceCount
		|| FVoxelLandPaletteValidation::GetSliceCount(*NormalArray) != SliceCount
		|| FVoxelLandPaletteValidation::GetSliceCount(*ORMHArray) != SliceCount)
	{
		OutError =
			FText::Format(LOCTEXT("InvalidResources",
							  "Palette {0} has missing or incompatible baked arrays or material. Bake the palette."),
				FText::FromString(GetPathName()));
		return false;
	}
	if (!bIsLegacy && !FVoxelLandPaletteValidation::IsMetadataValid(SlotMetadata))
	{
		OutError = FText::Format(
			LOCTEXT("InvalidMetadata", "Palette {0} has missing or incompatible slot metadata. Bake the palette."),
			FText::FromString(GetPathName()));
		return false;
	}
	return true;
}

bool UVoxelLandMaterialPalette::HasSingleSurfaceBake() const
{
	return BakeVersion == CurrentBakeVersion && SingleSurfaceVersion == CurrentSingleSurfaceVersion
		&& IsValid(MasterMaterial) && IsValid(SingleSurfaceMaster) && SingleSurfaceMaster != MasterMaterial
		&& SingleSurfaceMaster->GetOuter() == this && MasterMaterial->GetOuter() == this && IsValid(SlotMetadata);
}

#if WITH_EDITOR
bool UVoxelLandMaterialPalette::CaptureSourceFingerprints(
	TArray<FGuid>& OutFingerprints, bool bRequireCurrentSurfaces) const
{
	OutFingerprints.Reset(Surfaces.Num());
	for (const UVoxelLandSurfaceMaterial* Surface : Surfaces)
	{
		if (!Surface)
		{
			return false;
		}

		FString Key = FString::Printf(TEXT("%s/%.17g/%.17g/%.17g/%.17g/%.17g/%.17g/%d"), *Surface->SurfaceId.ToString(),
			Surface->TilePeriodCm, Surface->Tint.R, Surface->Tint.G, Surface->Tint.B, Surface->Tint.A,
			Surface->HeightBlendContrast, static_cast<int32>(Surface->bAllowOpaqueBlendHeight));
		FVoxelLandSurfaceSourceTextures Textures;
		FText SourceError;
		if (!Surface->ResolveSourceTextures(Textures, SourceError, bRequireCurrentSurfaces)
			|| !FVoxelLandPaletteValidation::AppendTextureFingerprint(Key, Textures.BaseColor)
			|| !FVoxelLandPaletteValidation::AppendTextureFingerprint(Key, Textures.Normal)
			|| !FVoxelLandPaletteValidation::AppendTextureFingerprint(Key, Textures.ORMH))
		{
			return false;
		}
		OutFingerprints.Add(FGuid::NewDeterministicGuid(Key));
	}
	return true;
}

bool UVoxelLandMaterialPalette::IsBakeStale(const bool bRequireCurrentSurfaces) const
{
	TArray<FGuid> Fingerprints;
	return !HasSingleSurfaceBake() || DerivedAppearanceVersion != CurrentDerivedAppearanceVersion
		|| SourceFingerprints.Num() != BakedSlots.Num()
		|| !CaptureSourceFingerprints(Fingerprints, bRequireCurrentSurfaces) || SourceFingerprints != Fingerprints;
}

EDataValidationResult UVoxelLandMaterialPalette::IsDataValid(FDataValidationContext& Context) const
{
	FText Error;
	if (!ValidateBake(Error))
	{
		Context.AddError(Error);
		return EDataValidationResult::Invalid;
	}
	if (IsBakeStale())
	{
		Context.AddWarning(LOCTEXT("StaleBake",
			"The palette sources or bake layout changed. The previous bake remains active until you bake again."));
	}
	const EDataValidationResult ParentResult = Super::IsDataValid(Context);
	return ParentResult == EDataValidationResult::Invalid ? ParentResult : EDataValidationResult::Valid;
}
#endif

#undef LOCTEXT_NAMESPACE
