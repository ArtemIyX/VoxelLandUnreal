#include "Materials/VoxelLandSurfaceMaterialBaker.h"
#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Data/Assets/Materials/VoxelLandSurfaceSourceTextures.h"
#include "Materials/VoxelLandEngineSurfaceCapture.h"
#include "Materials/VoxelLandMaterialArrayBaker.h"
#include "Materials/VoxelLandSurfaceBakeValidation.h"
#include "Materials/VoxelLandSurfaceCaptureOutput.h"
#include "Materials/VoxelLandSurfaceGraphPreflight.h"
#include "Materials/VoxelLandSurfacePixelPacking.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHI.h"
#include "ScopedTransaction.h"
#include "UObject/StrongObjectPtr.h"

#define LOCTEXT_NAMESPACE "VoxelLandSurfaceMaterialBaker"

class FVoxelLandSurfaceBakeSession final
{
public:
	static bool bIsBakingSurface;

	[[nodiscard]] static bool NeverCancel() { return false; }

	[[nodiscard]] static bool ValidateBudget(
		const UVoxelLandSurfaceMaterial& Surface, FVoxelLandSurfaceBakeValidation& Candidate, FText& Error)
	{
		const UVoxelLandMaterialPalette* Palette = Surface.MaterialRecipe.TargetPalette.Get();
		int32 Slots = 1;
		if (Palette)
		{
			bool bHasSurface = false;
			for (const UVoxelLandSurfaceMaterial* Entry : Palette->Surfaces)
			{
				bHasSurface |= Entry == &Surface;
			}
			Slots = Palette->Surfaces.Num() + static_cast<int32>(!bHasSurface);
		}
		if (Slots > UVoxelLandMaterialPalette::MaxSlots
			|| (GIsRHIInitialized && !GUsingNullRHI && static_cast<uint32>(Slots) > GetMaxTextureArrayLayers()))
		{
			Error = FText::Format(
				LOCTEXT("SlotsExceeded", "The selected palette would require {0} slots. The supported limit is {1}."),
				FText::AsNumber(Slots), FText::AsNumber(UVoxelLandMaterialPalette::MaxSlots));
			return false;
		}

		const FIntPoint Sizes[] = {Candidate.Spec.BaseColor.Size, Candidate.Spec.Normal.Size, Candidate.Spec.ORMH.Size};
		const TCHAR* const Names[] = {TEXT("Base Color"), TEXT("Normal"), TEXT("ORMH")};
		int64 ArraySource = 0;
		int64 Cooked = FVoxelLandMaterialPaletteLimits::MetadataBytes;
		int64 SurfaceSource = 0;
		int64 PeakChannel = 0;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Sizes); ++Index)
		{
			const FIntPoint Size = Sizes[Index];
			if (GIsRHIInitialized && !GUsingNullRHI
				&& (static_cast<uint32>(Size.X) > GetMax2DTextureDimension()
					|| static_cast<uint32>(Size.Y) > GetMax2DTextureDimension()))
			{
				Error =
					FText::Format(LOCTEXT("TextureExtent", "{0} size {1} exceeds the active renderer's texture limit."),
						FText::FromString(Names[Index]), FText::FromString(Size.ToString()));
				return false;
			}
			const int64 Bytes = static_cast<int64>(Size.X) * Size.Y * sizeof(FColor);
			const int64 RequiredSource = ArraySource + Bytes * Slots;
			if (!FVoxelLandMaterialArrayBaker::TryAddSourceBytes(Bytes, Slots, ArraySource))
			{
				return BudgetError(Surface, Names[Index], TEXT("array source"), RequiredSource,
					FVoxelLandMaterialArrayBaker::MaxStagedSourceBytes, Error);
			}
			Cooked += FVoxelLandMaterialArrayBaker::EstimateDesktopCookedSlice(Size.X, Size.Y) * Slots;
			if (Cooked > FVoxelLandMaterialArrayBaker::MaxCookedPayloadBytes)
			{
				return BudgetError(Surface, Names[Index], TEXT("cooked arrays"), Cooked,
					FVoxelLandMaterialArrayBaker::MaxCookedPayloadBytes, Error);
			}
			SurfaceSource += Bytes;
			PeakChannel = FMath::Max(PeakChannel, Bytes);
		}
		constexpr int64 MaxScratch = 256 * FVoxelLandMaterialArrayBaker::BytesPerMiB;
		// Captured channels, packed height, new and retained source textures, one target and its readback.
		const int64 PackedScalarBytes =
			static_cast<int64>(Candidate.Spec.ORMH.Size.X) * Candidate.Spec.ORMH.Size.Y * sizeof(FColor);
		const int64 Scratch = SurfaceSource * 3 + 2 * PackedScalarBytes + 2 * PeakChannel
							+ static_cast<int64>(FVoxelLandSurfaceBakeSpec::MaxExtent)
								  * FVoxelLandSurfaceBakeSpec::MaxExtent * sizeof(FColor);
		if (Scratch > MaxScratch)
		{
			return BudgetError(Surface, TEXT("Surface"), TEXT("editor scratch"), Scratch, MaxScratch, Error);
		}
		Candidate.EstimatedScratchBytes = Scratch;
		Candidate.EstimatedPaletteSourceBytes = ArraySource;
		Candidate.EstimatedPaletteCookedBytes = Cooked;
		return true;
	}

	[[nodiscard]] static TStrongObjectPtr<UTexture2D> MakeTexture(UVoxelLandSurfaceMaterial& Surface, const FName Name,
		const FVoxelLandSurfaceChannelSpec& Spec, TConstArrayView<FColor> Pixels,
		const TextureCompressionSettings Compression, bool bSRGB, bool bKeepAlpha)
	{
		TStrongObjectPtr<UTexture2D> Texture(NewObject<UTexture2D>(
			&Surface, MakeUniqueObjectName(&Surface, UTexture2D::StaticClass(), Name), RF_Transactional));
		Texture->PreEditChange(nullptr);
		Texture->CompressionSettings = Compression;
		Texture->CompressionNoAlpha = !bKeepAlpha;
		Texture->CompressionForceAlpha = bKeepAlpha;
		Texture->MipGenSettings = Spec.MipGenSettings;
		Texture->AddressX = TA_Wrap;
		Texture->AddressY = TA_Wrap;
		Texture->SRGB = bSRGB;
		Texture->Source.Init(
			Spec.Size.X, Spec.Size.Y, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Texture->PostEditChange();
		return Texture;
	}

	[[nodiscard]] static bool CheckCurrent(const UVoxelLandSurfaceMaterial& Surface,
		const FVoxelLandSurfaceBakeValidation& Input, TFunctionRef<bool()> IsCancelled, FText& Error)
	{
		if (IsCancelled())
		{
			Error = LOCTEXT("Cancelled", "Surface bake was cancelled.");
			return false;
		}
		FVoxelLandSurfaceBakeSpec CurrentSpec;
		FGuid CurrentFingerprint;
		if (!IsValid(&Surface) || Surface.SourceMode != EVoxelLandSurfaceSourceMode::UnrealMaterial
			|| !Surface.ResolveBakeSpec(CurrentSpec, Error)
			|| !Surface.CaptureMaterialFingerprint(CurrentSpec, CurrentFingerprint, Error) || CurrentSpec != Input.Spec
			|| CurrentFingerprint != Input.InputFingerprint)
		{
			Error = LOCTEXT("Superseded", "Surface inputs changed during capture. Run Bake Surface again.");
			return false;
		}
		return true;
	}

private:
	[[nodiscard]] static bool BudgetError(const UVoxelLandSurfaceMaterial& Surface, const TCHAR* Channel,
		const TCHAR* Kind, int64 Required, int64 Available, FText& Error)
	{
		Error = FText::Format(LOCTEXT("Budget", "{0}, {1}: {2} requires {3} bytes, with a limit of {4} bytes."),
			FText::FromString(Surface.MaterialRecipe.TargetPalette.IsNull()
								  ? Surface.GetPathName()
								  : Surface.MaterialRecipe.TargetPalette.ToString()),
			FText::FromString(Channel), FText::FromString(Kind), FText::AsNumber(Required), FText::AsNumber(Available));
		return false;
	}
};

bool FVoxelLandSurfaceBakeSession::bIsBakingSurface = false;

bool FVoxelLandSurfaceMaterialBaker::Validate(
	const UVoxelLandSurfaceMaterial& Surface, FVoxelLandSurfaceBakeValidation& Out, FText& Error)
{
	Error = FText::GetEmpty();
	if (!IsInGameThread() || Surface.SourceMode != EVoxelLandSurfaceSourceMode::UnrealMaterial)
	{
		Error = LOCTEXT("MaterialModeRequired", "Validate an Unreal Material source on the editor game thread.");
		return false;
	}
	FVoxelLandSurfaceBakeValidation Candidate;
	Candidate.Material = Surface.MaterialRecipe.SourceMaterial.LoadSynchronous();
	if (!IsValid(Candidate.Material))
	{
		Error = LOCTEXT("NoMaterial", "Select an Unreal Material or a saved Material Instance.");
		return false;
	}
	if (!Surface.ResolveBakeSpec(Candidate.Spec, Error)
		|| !FVoxelLandSurfaceBakeSession::ValidateBudget(Surface, Candidate, Error)
		|| !FVoxelLandSurfacePixelPacking::ValidateHeight(Surface, Error)
		|| !FVoxelLandSurfaceGraphPreflight::Validate(*Candidate.Material, Candidate.Channels, Error)
		|| !Surface.CaptureMaterialFingerprint(Candidate.Spec, Candidate.InputFingerprint, Error))
	{
		return false;
	}
	Out = Candidate;
	return true;
}

bool FVoxelLandSurfaceMaterialBaker::Bake(UVoxelLandSurfaceMaterial& Surface, FText& Error)
{
	return Bake(Surface, Error, FVoxelLandSurfaceBakeSession::NeverCancel);
}

bool FVoxelLandSurfaceMaterialBaker::Bake(UVoxelLandSurfaceMaterial& Surface, FText& Error,
	TFunctionRef<bool()> IsCancelled, IVoxelLandSurfaceCaptureBackend* CaptureOverride)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_BakeSurfaceMaterial);
	Error = FText::GetEmpty();
	if (!IsInGameThread() || FVoxelLandSurfaceBakeSession::bIsBakingSurface)
	{
		Error = LOCTEXT("Busy", "Bake Surface requires the editor game thread and one active capture at a time.");
		return false;
	}
	const TGuardValue<bool> InProgress(FVoxelLandSurfaceBakeSession::bIsBakingSurface, true);
	const TStrongObjectPtr<UVoxelLandSurfaceMaterial> SurfaceGuard(&Surface);
	FVoxelLandSurfaceBakeValidation Input;
	if (!Validate(Surface, Input, Error))
	{
		return false;
	}
	const TStrongObjectPtr<UMaterialInterface> MaterialGuard(Input.Material);
	FVoxelLandEngineSurfaceCapture EngineCapture;
	IVoxelLandSurfaceCaptureBackend& Capture = CaptureOverride ? *CaptureOverride : EngineCapture;
	const FName Profile = Capture.GetProfile();
	FVoxelLandSurfaceCaptureOutput Images;
	TArray<FColor> Packed;
	if (Profile.IsNone() || IsCancelled() || !Capture.Capture(Input, Images, IsCancelled, Error)
		|| !FVoxelLandSurfaceBakeSession::CheckCurrent(Surface, Input, IsCancelled, Error)
		|| !FVoxelLandSurfacePixelPacking::Pack(Surface, Input, Images, Packed, IsCancelled, Error))
	{
		if (Error.IsEmpty())
		{
			Error = IsCancelled() ? LOCTEXT("Cancelled", "Surface bake was cancelled.")
								  : LOCTEXT("CaptureFailure", "The surface capture did not return a complete result.");
		}
		return false;
	}
	Images.Occlusion.Pixels.Empty();
	Images.Roughness.Pixels.Empty();
	Images.Metallic.Pixels.Empty();
	const TStrongObjectPtr<UTexture2D> BaseColor = FVoxelLandSurfaceBakeSession::MakeTexture(
		Surface, TEXT("CapturedBaseColor"), Input.Spec.BaseColor, Images.BaseColor.Pixels, TC_BC7, true, false);
	Images.BaseColor.Pixels.Empty();
	const TStrongObjectPtr<UTexture2D> Normal = FVoxelLandSurfaceBakeSession::MakeTexture(
		Surface, TEXT("CapturedNormal"), Input.Spec.Normal, Images.Normal.Pixels, TC_Normalmap, false, false);
	Images.Normal.Pixels.Empty();
	const TStrongObjectPtr<UTexture2D> ORMH = FVoxelLandSurfaceBakeSession::MakeTexture(
		Surface, TEXT("CapturedORMH"), Input.Spec.ORMH, Packed, TC_BC7, false, true);
	Packed.Empty();

	FVoxelLandSurfaceGeneratedBake Staged;
	Staged.Version = FVoxelLandSurfaceGeneratedBake::CurrentVersion;
	Staged.Spec = Input.Spec;
	Staged.CaptureProfile = Profile;
	Staged.InputFingerprint = Input.InputFingerprint;
	Staged.BaseColor = BaseColor.Get();
	Staged.Normal = Normal.Get();
	Staged.ORMH = ORMH.Get();
	Staged.OutputFingerprint = Surface.GetOutputFingerprint({BaseColor.Get(), Normal.Get(), ORMH.Get()});
	if (!Staged.OutputFingerprint.IsValid()
		|| !FVoxelLandSurfaceBakeSession::CheckCurrent(Surface, Input, IsCancelled, Error))
	{
		if (Error.IsEmpty())
		{
			Error = LOCTEXT("InvalidStaging", "Unable to stage all three generated surface textures.");
		}
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("BakeSurfaceTransaction", "Bake VoxelLand Surface"));
	Surface.Modify();
	FVoxelLandSurfaceBakeValidation CurrentBudget = Input;
	if (!FVoxelLandSurfaceBakeSession::CheckCurrent(Surface, Input, IsCancelled, Error)
		|| !FVoxelLandSurfaceBakeSession::ValidateBudget(Surface, CurrentBudget, Error))
	{
		Transaction.Cancel();
		return false;
	}
	Surface.GeneratedSurface = MoveTemp(Staged);
	Surface.MarkPackageDirty();
	Surface.PostEditChange();
	return true;
}

#undef LOCTEXT_NAMESPACE
