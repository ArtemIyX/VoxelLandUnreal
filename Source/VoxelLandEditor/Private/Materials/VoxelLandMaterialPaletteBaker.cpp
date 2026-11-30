#include "Materials/VoxelLandMaterialPaletteBaker.h"

#include "VoxelLandMaterialArrayBaker.h"
#include "VoxelLandMaterialTextureChannel.h"
#include "Materials/VoxelLandTerrainMaterialBuilder.h"
#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Data/Assets/Materials/VoxelLandSurfaceSourceTextures.h"
#include "Rendering/Materials/VoxelLandTerrainHandoffParameters.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Materials/Material.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "VoxelLandMaterialPaletteBaker"

class FVoxelLandMaterialPaletteAuthoring final
{
public:
	static bool bIsBaking;

	[[nodiscard]] static bool BuildSlots(
		const UVoxelLandMaterialPalette& Palette, TArray<FVoxelLandMaterialPaletteSlot>& OutSlots, FText& OutError)
	{
		if (Palette.Surfaces.IsEmpty() || Palette.Surfaces.Num() > UVoxelLandMaterialPalette::MaxSlots)
		{
			OutError = FText::Format(
				LOCTEXT("SlotCount", "Add between 1 and {0} surfaces. Slot zero is the required fallback."),
				FText::AsNumber(UVoxelLandMaterialPalette::MaxSlots));
			return false;
		}

		TSet<FGuid> Ids;
		OutSlots.Reserve(Palette.Surfaces.Num());
		for (int32 Index = 0; Index < Palette.Surfaces.Num(); ++Index)
		{
			const UVoxelLandSurfaceMaterial* Surface = Palette.Surfaces[Index];
			if (!Surface)
			{
				OutError =
					FText::Format(LOCTEXT("MissingSlot", "Select a surface for slot {0}."), FText::AsNumber(Index));
				return false;
			}
			FVoxelLandSurfaceSourceTextures Textures;
			FText SourceError;
			if (!Surface->ResolveSourceTextures(Textures, SourceError))
			{
				OutError = FText::Format(LOCTEXT("BadSurfaceBake", "Slot {0} ({1}): {2}"), FText::AsNumber(Index),
					FText::FromString(Surface->GetPathName()), SourceError);
				return false;
			}
			FVoxelLandMaterialPaletteSlot Slot;
			Slot.SurfaceId = Surface->SurfaceId;
			Slot.TilePeriodCm = Surface->TilePeriodCm;
			Slot.Tint = Surface->Tint;
			Slot.HeightBlendContrast = Surface->HeightBlendContrast;
			if (!Slot.IsValid() || Ids.Contains(Slot.SurfaceId))
			{
				OutError = FText::Format(
					LOCTEXT("BadSlot", "Slot {0} ({1}) has invalid appearance parameters or a duplicate surface ID."),
					FText::AsNumber(Index), FText::FromString(Surface->GetPathName()));
				return false;
			}
			Ids.Add(Slot.SurfaceId);
			OutSlots.Add(Slot);
		}
		return true;
	}

	static void BuildMacroColors(
		const UVoxelLandMaterialPalette& Palette, TArrayView<FVoxelLandMaterialPaletteSlot> Slots)
	{
		constexpr int32 MaxSampleAxis = 16;
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			FVoxelLandSurfaceSourceTextures Textures;
			FText SourceError;
			if (!Palette.Surfaces.IsValidIndex(Index) || !Palette.Surfaces[Index]
				|| !Palette.Surfaces[Index]->ResolveSourceTextures(Textures, SourceError, false) || !Textures.BaseColor
				|| !Textures.BaseColor->Source.IsValid())
			{
				continue;
			}
			UTexture2D* const Texture = Textures.BaseColor;
			const FTextureSource::FMipLock Source(FTextureSource::ELockState::ReadOnly, &Texture->Source, 0);
			if (!Source.IsValid())
			{
				continue;
			}

			const FColor* Pixels = static_cast<const FColor*>(Source.GetRawData());
			const int32 Width = static_cast<int32>(Texture->Source.GetSizeX());
			const int32 Height = static_cast<int32>(Texture->Source.GetSizeY());
			const int32 SampleWidth = FMath::Min(Width, MaxSampleAxis);
			const int32 SampleHeight = FMath::Min(Height, MaxSampleAxis);
			FLinearColor Sum = FLinearColor::Transparent;
			for (int32 Y = 0; Y < SampleHeight; ++Y)
			{
				const int32 SourceY = (2 * Y + 1) * Height / (2 * SampleHeight);
				for (int32 X = 0; X < SampleWidth; ++X)
				{
					const int32 SourceX = (2 * X + 1) * Width / (2 * SampleWidth);
					Sum += FLinearColor::FromSRGBColor(Pixels[SourceX + Width * SourceY]);
				}
			}
			FLinearColor Color = (Sum / float(SampleWidth * SampleHeight)) * Slots[Index].Tint;
			Color.A = 1.0f;
			Slots[Index].DistantMacroColor = Color;
		}
	}

	[[nodiscard]] static UTexture2D* BuildMetadata(
		UVoxelLandMaterialPalette& Palette, TConstArrayView<FVoxelLandMaterialPaletteSlot> Slots)
	{
		using FLimits = FVoxelLandMaterialPaletteLimits;
		static_assert(sizeof(FLinearColor) == 4 * sizeof(float));
		FLinearColor Pixels[FLimits::MaxSlots * FLimits::MetadataRows];
		for (int32 Index = 0; Index < FLimits::MaxSlots; ++Index)
		{
			const FVoxelLandMaterialPaletteSlot& Slot = Slots[Slots.IsValidIndex(Index) ? Index : 0];
			Pixels[Index] = FLinearColor(Slot.Tint.R, Slot.Tint.G, Slot.Tint.B, Slot.HeightBlendContrast);
			Pixels[FLimits::MaxSlots + Index] = FLinearColor(static_cast<float>(Slot.TilePeriodCm), 0.0f, 0.0f, 0.0f);
		}
		const FName Name = MakeUniqueObjectName(&Palette, UTexture2D::StaticClass(), TEXT("SlotMetadata"));
		UTexture2D* Texture = NewObject<UTexture2D>(&Palette, Name);
		Texture->PreEditChange(nullptr);
		Texture->CompressionSettings = TC_HDR_F32;
		Texture->MipGenSettings = TMGS_NoMipmaps;
		Texture->LODGroup = TEXTUREGROUP_Pixels2D;
		Texture->Filter = TF_Nearest;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->SRGB = false;
		Texture->NeverStream = true;
		Texture->Source.Init(
			FLimits::MaxSlots, FLimits::MetadataRows, 1, 1, TSF_RGBA32F, reinterpret_cast<const uint8*>(Pixels));
		Texture->PostEditChange();
		return Texture;
	}

	static FGuid MakeShadingIdentity(TConstArrayView<FGuid> SourceFingerprints, int32 SingleSurfaceVersion)
	{
		FString Key = FString::Printf(TEXT("VoxelLandPaletteBake/%d/SingleSurface/%d/Handoff/%d/MacroColor/1/"),
			UVoxelLandMaterialPalette::CurrentBakeVersion, SingleSurfaceVersion,
			FVoxelLandTerrainHandoffParameters::ShaderVersion);
		for (const FGuid& Fingerprint : SourceFingerprints)
		{
			Key += Fingerprint.ToString(EGuidFormats::Digits);
		}
		return FGuid::NewDeterministicGuid(Key);
	}

	[[nodiscard]] static bool BuildResources(
		UVoxelLandMaterialPalette& Palette, UVoxelLandMaterialPalette& Staged, FText& OutError)
	{
		Staged.BaseColorArray =
			FVoxelLandMaterialArrayBaker::Build(Palette, EVoxelLandMaterialTextureChannel::BaseColor, OutError);
		if (!Staged.BaseColorArray)
		{
			return false;
		}
		Staged.NormalArray =
			FVoxelLandMaterialArrayBaker::Build(Palette, EVoxelLandMaterialTextureChannel::Normal, OutError);
		if (!Staged.NormalArray)
		{
			return false;
		}
		Staged.ORMHArray =
			FVoxelLandMaterialArrayBaker::Build(Palette, EVoxelLandMaterialTextureChannel::ORMH, OutError);
		if (!Staged.ORMHArray)
		{
			return false;
		}
		Staged.SlotMetadata = BuildMetadata(Palette, Staged.BakedSlots);
		if (!FVoxelLandMaterialArrayBaker::ValidateCookedBudget(Staged, OutError))
		{
			return false;
		}
		const FName Name = MakeUniqueObjectName(&Palette, UMaterial::StaticClass(), TEXT("IndexedTerrainMaster"));
		Staged.MasterMaterial = FVoxelLandTerrainMaterialBuilder::Build(&Palette, Name, Staged);
		const FName SingleSurfaceName =
			MakeUniqueObjectName(&Palette, UMaterial::StaticClass(), TEXT("SingleSurfaceTerrainMaster"));
		Staged.SingleSurfaceMaster = FVoxelLandTerrainMaterialBuilder::Build(&Palette, SingleSurfaceName, Staged, true);
		if (!Staged.SingleSurfaceMaster)
		{
			OutError = LOCTEXT("MissingSingleSurfaceMaster", "Could not build the single-surface terrain material.");
			return false;
		}
		return Staged.ValidateBake(OutError);
	}
};

bool FVoxelLandMaterialPaletteAuthoring::bIsBaking = false;

bool FVoxelLandMaterialPaletteBaker::Bake(UVoxelLandMaterialPalette& Palette, FText& OutError)
{
	if (!IsInGameThread() || FVoxelLandMaterialPaletteAuthoring::bIsBaking)
	{
		OutError = LOCTEXT("WrongThread", "Palette baking requires the game thread and one active bake.");
		return false;
	}
	const TGuardValue<bool> InProgress(FVoxelLandMaterialPaletteAuthoring::bIsBaking, true);
	const TStrongObjectPtr<UVoxelLandMaterialPalette> PaletteGuard(&Palette);
	OutError = FText::GetEmpty();
	const TStrongObjectPtr<UVoxelLandMaterialPalette> Staged(
		NewObject<UVoxelLandMaterialPalette>(GetTransientPackage()));
	if (!FVoxelLandMaterialPaletteAuthoring::BuildSlots(Palette, Staged->BakedSlots, OutError)
		|| !FVoxelLandMaterialArrayBaker::ValidateSourceBudget(Palette, OutError))
	{
		return false;
	}
	TArray<FGuid> SourceFingerprints;
	if (!Palette.CaptureSourceFingerprints(SourceFingerprints))
	{
		OutError =
			LOCTEXT("ChangedSources", "Unable to fingerprint the source art. Verify the textures and bake again.");
		return false;
	}

	Staged->BakeVersion = UVoxelLandMaterialPalette::CurrentBakeVersion;
	Staged->SingleSurfaceVersion = UVoxelLandMaterialPalette::CurrentSingleSurfaceVersion;
	Staged->LayoutIdentity = UVoxelLandMaterialPalette::MakeLayoutIdentity(Staged->BakedSlots);
	Staged->ShadingIdentity =
		FVoxelLandMaterialPaletteAuthoring::MakeShadingIdentity(SourceFingerprints, Staged->SingleSurfaceVersion);
	if (!FVoxelLandMaterialPaletteAuthoring::BuildResources(Palette, *Staged, OutError))
	{
		return false;
	}
	FVoxelLandMaterialPaletteAuthoring::BuildMacroColors(Palette, Staged->BakedSlots);
	Palette.Modify();
	TArray<FGuid> CheckedFingerprints;
	if (!Palette.CaptureSourceFingerprints(CheckedFingerprints) || CheckedFingerprints != SourceFingerprints)
	{
		OutError = LOCTEXT("SourcesChangedDuringBake", "Palette sources changed during baking. Bake again.");
		return false;
	}

	Palette.BakeVersion = Staged->BakeVersion;
	Palette.LayoutIdentity = Staged->LayoutIdentity;
	Palette.ShadingIdentity = Staged->ShadingIdentity;
	Palette.DerivedAppearanceVersion = UVoxelLandMaterialPalette::CurrentDerivedAppearanceVersion;
	Palette.BakedSlots = MoveTemp(Staged->BakedSlots);
	Palette.BaseColorArray = Staged->BaseColorArray;
	Palette.NormalArray = Staged->NormalArray;
	Palette.ORMHArray = Staged->ORMHArray;
	Palette.SlotMetadata = Staged->SlotMetadata;
	Palette.MasterMaterial = Staged->MasterMaterial;
	Palette.SingleSurfaceMaster = Staged->SingleSurfaceMaster;
	Palette.SingleSurfaceVersion = Staged->SingleSurfaceVersion;
	Palette.SourceFingerprints = MoveTemp(SourceFingerprints);
	Palette.MarkPackageDirty();
	Palette.PostEditChange();
	return true;
}

#undef LOCTEXT_NAMESPACE
