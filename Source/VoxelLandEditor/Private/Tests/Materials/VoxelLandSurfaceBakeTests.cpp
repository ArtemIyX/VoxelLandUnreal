#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Data/Assets/Materials/VoxelLandSurfaceSourceTextures.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Materials/IVoxelLandSurfaceCaptureBackend.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/VoxelLandMaterialPaletteBaker.h"
#include "Materials/VoxelLandSurfaceBakeValidation.h"
#include "Materials/VoxelLandSurfaceCaptureOutput.h"
#include "Materials/VoxelLandSurfaceMaterialBaker.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RHI.h"

namespace VoxelLandSurfaceBakeTests
{
UTexture2D* MakeSource(UObject& Outer, FIntPoint Size, FColor Value, bool bSRGB)
{
	UTexture2D* Texture = NewObject<UTexture2D>(&Outer);
	Texture->SRGB = bSRGB;
	Texture->AddressX = Texture->AddressY = TA_Wrap;
	Texture->MipGenSettings = TMGS_NoMipmaps;
	TArray<FColor> Pixels;
	Pixels.Init(Value, Size.X * Size.Y);
	Texture->Source.Init(Size.X, Size.Y, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
	return Texture;
}

UVoxelLandSurfaceMaterial* MakeManual(UObject& Outer, FColor Color)
{
	UVoxelLandSurfaceMaterial* Surface = NewObject<UVoxelLandSurfaceMaterial>(&Outer);
	Surface->BaseColor = MakeSource(*Surface, FIntPoint(8, 4), Color, true);
	Surface->Normal = MakeSource(*Surface, FIntPoint(2, 4), FColor(128, 128, 255, 255), false);
	Surface->Normal->CompressionSettings = TC_Normalmap;
	Surface->ORMH = MakeSource(*Surface, FIntPoint(4, 4), FColor(255, 128, 0, 96), false);
	return Surface;
}

template <class TExpression> TExpression* AddExpression(UMaterial& Material)
{
	TExpression* Node = NewObject<TExpression>(&Material);
	Node->Material = &Material;
	Material.GetExpressionCollection().AddExpression(Node);
	return Node;
}

UVoxelLandSurfaceMaterial* MakeProcedural(UObject& Outer)
{
	UVoxelLandSurfaceMaterial* Surface = NewObject<UVoxelLandSurfaceMaterial>(&Outer);
	UMaterial* Material = NewObject<UMaterial>(Surface);
	UMaterialEditorOnlyData& Data = *Material->GetEditorOnlyData();
	UMaterialExpressionConstant3Vector* Base = AddExpression<UMaterialExpressionConstant3Vector>(*Material);
	Base->Constant = FLinearColor(0.25f, 0.5f, 0.75f);
	Data.BaseColor.Connect(0, Base);
	UMaterialExpressionConstant3Vector* Normal = AddExpression<UMaterialExpressionConstant3Vector>(*Material);
	Normal->Constant = FLinearColor(0.6f, 0.f, 0.8f);
	Data.Normal.Connect(0, Normal);
	UMaterialExpressionConstant* Scalar = AddExpression<UMaterialExpressionConstant>(*Material);
	Scalar->R = 0.4f;
	Data.AmbientOcclusion.Connect(0, Scalar);
	Data.Roughness.Connect(0, Scalar);
	Data.Metallic.Connect(0, Scalar);
	Surface->SourceMode = EVoxelLandSurfaceSourceMode::UnrealMaterial;
	Surface->MaterialRecipe.SourceMaterial = Material;
	Surface->MaterialRecipe.Resolution = FIntPoint(4, 4);
	return Surface;
}

FColor Pixel(UTexture& Texture, int32 Index = 0)
{
	const FTextureSource::FMipLock Mip(FTextureSource::ELockState::ReadOnly, &Texture.Source, 0);
	return Mip.IsValid() ? static_cast<const FColor*>(Mip.GetRawData())[Index] : FColor::Transparent;
}

class FCaptureFixture final : public IVoxelLandSurfaceCaptureBackend
{
public:
	enum class EMode : uint8
	{
		Success,
		FailAfterBase,
		WrongNormalSize
	};

	FName GetProfile() const override { return TEXT("VoxelLandTestCapture"); }

	bool Capture(const FVoxelLandSurfaceBakeValidation& Input, FVoxelLandSurfaceCaptureOutput& Out,
		TFunctionRef<bool()> IsCancelled, FText& Error) override
	{
		++Invocations;
		Fill(Out.BaseColor, Input.Spec.BaseColor.Size, FColor(64, 128, 192, 255));
		if (Mode == EMode::FailAfterBase)
		{
			Error = FText::FromString(TEXT("Synthetic readback failed after Base Color."));
			return false;
		}
		Fill(Out.Normal, Input.Spec.Normal.Size, FColor(204, 128, 230, 255));
		Fill(Out.Occlusion, Input.Spec.ORMH.Size, FColor(35, 35, 35, 255));
		Fill(Out.Roughness, Input.Spec.ORMH.Size, FColor(110, 110, 110, 255));
		Fill(Out.Metallic, Input.Spec.ORMH.Size, FColor(207, 207, 207, 255));
		if (Mode == EMode::WrongNormalSize)
		{
			Out.Normal.Pixels.Pop();
		}
		if (OnCaptured)
		{
			OnCaptured();
		}
		return !IsCancelled();
	}

	EMode Mode = EMode::Success;
	int32 Invocations = 0;
	TFunction<void()> OnCaptured;

private:
	static void Fill(FVoxelLandSurfaceCaptureImage& Image, FIntPoint Extent, FColor Value)
	{
		Image.Size = Extent;
		Image.bIsLinear = true;
		Image.Pixels.Init(Value, Extent.X * Extent.Y);
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSurfaceBakeLegacyTest, "VoxelLand.Materials.SurfaceBake.Legacy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandSurfaceBakeLegacyTest::RunTest(const FString&)
{
	using namespace VoxelLandSurfaceBakeTests;
	UVoxelLandMaterialPalette* Palette = NewObject<UVoxelLandMaterialPalette>();
	const FColor Red(220, 40, 10);
	const FColor Green(20, 180, 30);
	UVoxelLandSurfaceMaterial* First = MakeManual(*Palette, Red);
	UVoxelLandSurfaceMaterial* Second = MakeManual(*Palette, Green);
	Palette->Surfaces = {First, Second};
	First->TilePeriodCm = 640;
	First->Tint = FLinearColor(0.8f, 0.7f, 0.6f);
	const FGuid FirstId = First->SurfaceId;
	const FGuid SecondId = Second->SurfaceId;
	FText Error;
	if (!TestTrue(TEXT("Texture-authored palette bakes"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	const FGuid Layout = Palette->LayoutIdentity;
	const FGuid Shading = Palette->ShadingIdentity;
	TestTrue(TEXT("Existing manual surfaces default to Textures and preserve their ordered IDs"),
		First->SourceMode == EVoxelLandSurfaceSourceMode::Textures
			&& Second->SourceMode == EVoxelLandSurfaceSourceMode::Textures && FirstId.IsValid() && SecondId.IsValid()
			&& FirstId != SecondId && Palette->BakedSlots.Num() == 2 && Palette->BakedSlots[0].SurfaceId == FirstId
			&& Palette->BakedSlots[1].SurfaceId == SecondId && Palette->BakedSlots[0].TilePeriodCm == 640);
	TestTrue(TEXT("Manual texture array preserves ordered source bytes independently of tint"),
		Pixel(*Palette->BaseColorArray, 0) == Red && Pixel(*Palette->BaseColorArray, 32) == Green
			&& Pixel(*Palette->ORMHArray, 16) == FColor(255, 128, 0, 96));
	First->MaterialRecipe.Resolution = FIntPoint(512, 1024);
	First->MaterialRecipe.ConstantHeight = 0.125f;
	First->MaterialRecipe.TargetPalette = Palette;
	TestFalse(TEXT("Unused material recipe settings do not stale the manual fingerprint"), Palette->IsBakeStale());
	if (!TestTrue(TEXT("Rebake manual sources with inactive recipe changes"),
			FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("Manual rebake preserves layout and shading identities"),
		Palette->LayoutIdentity == Layout && Palette->ShadingIdentity == Shading);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSurfaceBakeTransactionTest, "VoxelLand.Materials.SurfaceBake.Transaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandSurfaceBakeTransactionTest::RunTest(const FString&)
{
	using namespace VoxelLandSurfaceBakeTests;
	UVoxelLandMaterialPalette* Palette = NewObject<UVoxelLandMaterialPalette>();
	UVoxelLandSurfaceMaterial* Manual = MakeManual(*Palette, FColor(170, 80, 20));
	UVoxelLandSurfaceMaterial* Surface = MakeProcedural(*Palette);
	Palette->Surfaces = {Manual, Surface};
	Surface->MaterialRecipe.TargetPalette = Palette;
	Surface->MaterialRecipe.ConstantHeight = 0.25f;
	Surface->Tint = FLinearColor(0.12f, 0.24f, 0.48f);
	const FGuid SurfaceId = Surface->SurfaceId;
	FText Error;
	FCaptureFixture Capture;
	const auto NeverCancel = [] {
		return false;
	};
	FVoxelLandSurfaceBakeValidation Validated;
	if (!TestTrue(TEXT("Validate a mixed palette recipe"),
			FVoxelLandSurfaceMaterialBaker::Validate(*Surface, Validated, Error))
		|| !TestTrue(TEXT("Publish first fake capture"),
			FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, NeverCancel, &Capture)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("The fallback's three channel sizes are inherited independently"),
		Validated.Spec.BaseColor.Size == FIntPoint(8, 4) && Validated.Spec.Normal.Size == FIntPoint(2, 4)
			&& Validated.Spec.ORMH.Size == FIntPoint(4, 4) && Validated.EstimatedScratchBytes > 0);
	const FVoxelLandSurfaceGeneratedBake Good = Surface->GeneratedSurface;
	if (!TestTrue(TEXT("Complete texture set and versioned provenance resolve"),
			Good.BaseColor && Good.Normal && Good.ORMH && Good.InputFingerprint.IsValid()
				&& Good.OutputFingerprint.IsValid() && Good.CaptureProfile == Capture.GetProfile()
				&& Surface->IsGeneratedSurfaceCurrent(Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("Generated textures use the surface as owner, one BGRA8 mip, and wrapping address modes"),
		Good.BaseColor->GetOuter() == Surface && Good.Normal->GetOuter() == Surface && Good.ORMH->GetOuter() == Surface
			&& Good.BaseColor->Source.GetFormat() == TSF_BGRA8 && Good.Normal->Source.GetFormat() == TSF_BGRA8
			&& Good.ORMH->Source.GetFormat() == TSF_BGRA8 && Good.ORMH->Source.GetNumMips() == 1
			&& Good.BaseColor->AddressX == TA_Wrap && Good.BaseColor->AddressY == TA_Wrap
			&& Good.Normal->AddressX == TA_Wrap && Good.Normal->AddressY == TA_Wrap && Good.ORMH->AddressX == TA_Wrap
			&& Good.ORMH->AddressY == TA_Wrap);
	TestTrue(TEXT("Only Base Color is sRGB and ORMH retains alpha"),
		Good.BaseColor->SRGB && !Good.Normal->SRGB && !Good.ORMH->SRGB && Good.ORMH->CompressionForceAlpha
			&& !Good.ORMH->CompressionNoAlpha && !Good.Normal->bFlipGreenChannel);
	const bool bOriginalCompressionNoAlpha = Good.ORMH->CompressionNoAlpha;
	Good.ORMH->CompressionNoAlpha = true;
	TestFalse(TEXT("Discarding generated ORMH alpha invalidates the baked surface fingerprint"),
		Surface->IsGeneratedSurfaceCurrent(Error));
	Good.ORMH->CompressionNoAlpha = bOriginalCompressionNoAlpha;
	TestTrue(TEXT("Restoring the generated ORMH compression flag restores freshness"),
		Surface->IsGeneratedSurfaceCurrent(Error));
	const FColor GoodBase = Pixel(*Good.BaseColor);
	const FColor GoodNormal = Pixel(*Good.Normal);
	const FColor GoodORMH = Pixel(*Good.ORMH);
	TestEqual(TEXT("Base Color linear bytes receive exactly one sRGB conversion and no tint"), GoodBase,
		FColor(137, 188, 225, 255));
	TestTrue(TEXT("Directional normal remains linear and preserves X and Y sign convention"),
		FMath::Abs(int32(GoodNormal.R) - 204) <= 1 && FMath::Abs(int32(GoodNormal.G) - 128) <= 1
			&& FMath::Abs(int32(GoodNormal.B) - 230) <= 1);
	TestEqual(TEXT("AO Roughness Metallic and quantized constant height are packed independently"), GoodORMH,
		FColor(35, 110, 207, 64));

	if (!TestTrue(TEXT("Generated and manual surfaces can share one palette"),
			FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	const FGuid PaletteLayout = Palette->LayoutIdentity;
	const FGuid PaletteShading = Palette->ShadingIdentity;
	UTexture2DArray* const LastPaletteORMH = Palette->ORMHArray;
	const auto ExpectLastGood = [&](const TCHAR* Context) {
		const FVoxelLandSurfaceGeneratedBake& Kept = Surface->GeneratedSurface;
		TestTrue(Context, Surface->SurfaceId == SurfaceId && Kept.BaseColor == Good.BaseColor
							  && Kept.Normal == Good.Normal && Kept.ORMH == Good.ORMH && Kept.Version == Good.Version
							  && Kept.Spec == Good.Spec && Kept.InputFingerprint == Good.InputFingerprint
							  && Kept.OutputFingerprint == Good.OutputFingerprint && Pixel(*Kept.BaseColor) == GoodBase
							  && Pixel(*Kept.Normal) == GoodNormal && Pixel(*Kept.ORMH) == GoodORMH);
	};

	const int32 OriginalSlotCount = Palette->Surfaces.Num();
	const int32 BeforePaletteGrowth = Capture.Invocations;
	Capture.OnCaptured = [&] {
		Palette->Surfaces.SetNum(UVoxelLandMaterialPalette::MaxSlots + 1);
	};
	TestFalse(TEXT("Growing the target palette over capacity during capture blocks publication"),
		FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, NeverCancel, &Capture));
	TestTrue(TEXT("The slot budget is checked again after the fake capture ran"),
		Capture.Invocations == BeforePaletteGrowth + 1 && Error.ToString().Contains(TEXT("supported limit")));
	Palette->Surfaces.SetNum(OriginalSlotCount);
	Capture.OnCaptured = nullptr;
	ExpectLastGood(TEXT("A palette that grows over capacity preserves last-good pixels and manifest"));

	Capture.Mode = FCaptureFixture::EMode::FailAfterBase;
	TestFalse(TEXT("Partial property readback cannot publish"),
		FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, NeverCancel, &Capture));
	ExpectLastGood(TEXT("Failed readback preserves last-good pixels and manifest"));
	Capture.Mode = FCaptureFixture::EMode::WrongNormalSize;
	TestFalse(TEXT("Malformatted property readback cannot publish"),
		FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, NeverCancel, &Capture));
	ExpectLastGood(TEXT("Malformed image preserves last-good pixels and manifest"));
	Capture.Mode = FCaptureFixture::EMode::Success;
	const int32 BeforeCancellation = Capture.Invocations;
	TestFalse(TEXT("A cancelled bake does not start capture"),
		FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, [] { return true; }, &Capture));
	TestEqual(TEXT("Pre-cancelled request consumes no capture slot"), Capture.Invocations, BeforeCancellation);
	bool bCancelled = false;
	Capture.OnCaptured = [&] {
		bCancelled = true;
	};
	TestFalse(TEXT("Cancellation after readback cannot publish"),
		FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, [&] { return bCancelled; }, &Capture));
	ExpectLastGood(TEXT("Cancellation preserves last-good pixels and manifest"));
	Capture.OnCaptured = [&] {
		Surface->MaterialRecipe.ConstantHeight = 0.75f;
	};
	TestFalse(TEXT("An input changed during capture supersedes that result"),
		FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, NeverCancel, &Capture));
	ExpectLastGood(TEXT("Superseded capture preserves last-good pixels and manifest"));
	Capture.OnCaptured = nullptr;
	TestFalse(TEXT("Changed recipe marks the generated surface stale"), Surface->IsGeneratedSurfaceCurrent(Error));
	TestTrue(
		TEXT("Stale material diagnoses the need for a surface bake"), Error.ToString().Contains(TEXT("Bake Surface")));
	TestFalse(TEXT("A stale procedural source blocks rebaking its palette"),
		FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	TestTrue(TEXT("Palette rollback preserves the last resources and IDs"),
		Palette->ORMHArray == LastPaletteORMH && Palette->LayoutIdentity == PaletteLayout
			&& Palette->ShadingIdentity == PaletteShading && Palette->BakedSlots[1].SurfaceId == SurfaceId);

	const FColor Heights[] = {FColor(0, 0, 0), FColor(64, 0, 0), FColor(128, 0, 0), FColor(192, 0, 0)};
	UTexture2D* Height = MakeSource(*Surface, FIntPoint(2, 2), FColor::Black, false);
	Height->Source.Init(2, 2, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Heights));
	Surface->MaterialRecipe.HeightMode = EVoxelLandSurfaceHeightMode::Texture;
	Surface->MaterialRecipe.HeightTexture = Height;
	if (!TestTrue(TEXT("A readable linear height texture rebakes"),
			FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error, NeverCancel, &Capture)))
	{
		AddError(Error.ToString());
		return false;
	}
	const FColor AtWrap = Pixel(*Surface->GeneratedSurface.ORMH, 0);
	const FColor AtInterior = Pixel(*Surface->GeneratedSurface.ORMH, 10);
	TestTrue(TEXT("Height uses wrapping bilinear red samples without changing the ORMH color lanes"),
		AtWrap == FColor(35, 110, 207, 48) && AtInterior == FColor(35, 110, 207, 144));
	Height->SRGB = true;
	TestFalse(TEXT("An sRGB height texture is rejected before GPU work"),
		FVoxelLandSurfaceMaterialBaker::Validate(*Surface, Validated, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSurfaceBakePreflightTest, "VoxelLand.Materials.SurfaceBake.Preflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandSurfaceBakePreflightTest::RunTest(const FString&)
{
	using namespace VoxelLandSurfaceBakeTests;
	UVoxelLandSurfaceMaterial* Surface = MakeProcedural(*GetTransientPackage());
	UMaterial* Material = CastChecked<UMaterial>(Surface->MaterialRecipe.SourceMaterial.LoadSynchronous());
	UMaterialEditorOnlyData& Data = *Material->GetEditorOnlyData();
	UMaterialExpressionTextureCoordinate* UV = AddExpression<UMaterialExpressionTextureCoordinate>(*Material);
	UMaterialExpressionTime* Time = AddExpression<UMaterialExpressionTime>(*Material);
	UMaterialExpressionWorldPosition* Position = AddExpression<UMaterialExpressionWorldPosition>(*Material);
	FVoxelLandSurfaceBakeValidation Validation;
	FText Error;
	const auto Reject = [&](const TCHAR* Property, const UMaterialExpression& Expression, const TCHAR* Reason) {
		TestFalse(TEXT("Reject incompatible contributing material expression"),
			FVoxelLandSurfaceMaterialBaker::Validate(*Surface, Validation, Error));
		const FString Diagnostic = Error.ToString();
		const FString Compact = Diagnostic.Replace(TEXT(" "), TEXT(""));
		TestTrue(
			FString::Printf(
				TEXT("Diagnostic names the affected asset, output, expression, and reason. Received: %s"), *Diagnostic),
			Diagnostic.Contains(Material->GetPathName()) && Compact.Contains(Property)
				&& Diagnostic.Contains(Expression.GetPathName()) && Diagnostic.Contains(Reason));
	};

	Data.BaseColor.Connect(0, UV);
	if (!TestTrue(TEXT("A connected UV0 passes validation with unrelated expressions unreachable"),
			FVoxelLandSurfaceMaterialBaker::Validate(*Surface, Validation, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("A valid UV0 graph marks its Base Color for capture"),
		EnumHasAnyFlags(Validation.Channels, EVoxelLandSurfaceCaptureChannels::BaseColor));

	Data.BaseColor.Connect(0, Time);
	Reject(TEXT("BaseColor"), *Time, TEXT("supported UV0 tile graph subset"));
	Data.BaseColor.Connect(0, Position);
	Reject(TEXT("BaseColor"), *Position, TEXT("supported UV0 tile graph subset"));
	Data.BaseColor.Connect(0, UV);
	UMaterialExpressionConstant* Constant = AddExpression<UMaterialExpressionConstant>(*Material);
	Constant->R = 0.2f;
	Data.EmissiveColor.Connect(0, Constant);
	Reject(TEXT("EmissiveColor"), *Constant, TEXT("no terrain channel"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSurfaceBakeNullRHITest, "VoxelLand.Materials.SurfaceBake.NullRHI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandSurfaceBakeNullRHITest::RunTest(const FString&)
{
	using namespace VoxelLandSurfaceBakeTests;
	if (!GUsingNullRHI && FApp::CanEverRender())
	{
		AddInfo(TEXT("Run with -nullrhi to exercise renderer absence."));
		return true;
	}
	UVoxelLandSurfaceMaterial* Surface = MakeProcedural(*GetTransientPackage());
	FText Error;
	TestFalse(TEXT("The production backend refuses a bake without rendering"),
		FVoxelLandSurfaceMaterialBaker::Bake(*Surface, Error));
	TestTrue(TEXT("NullRHI diagnostic identifies rendering as the missing prerequisite"),
		Error.ToString().Contains(TEXT("render"), ESearchCase::IgnoreCase));
	TestTrue(TEXT("NullRHI cannot publish a generated texture set"), Surface->GeneratedSurface.Version == 0);
	return true;
}

#endif
