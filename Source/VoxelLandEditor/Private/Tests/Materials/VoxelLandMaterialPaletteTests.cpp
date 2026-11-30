#if WITH_DEV_AUTOMATION_TESTS

#include "../../Materials/VoxelLandMaterialArrayBaker.h"
#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Assets/Materials/VoxelLandMaterialSetup.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Materials/VoxelLandMaterialPaletteBaker.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "RHI.h"
#include "ShaderCompiler.h"

class FVoxelLandMaterialPaletteFixture final
{
public:
	static constexpr int32 Extent = 4;
	static constexpr uint8 Height = 96;
	static const FColor AlbedoA;
	static const FColor AlbedoB;

	[[nodiscard]] static UTexture2D* MakeSource(
		const FColor Color, const bool bIsSRGB, const int32 SourceExtent = Extent)
	{
		UTexture2D* Texture = NewObject<UTexture2D>();
		Texture->SRGB = bIsSRGB;
		TArray<FColor> Pixels;
		Pixels.Init(Color, SourceExtent * SourceExtent);
		Texture->Source.Init(
			SourceExtent, SourceExtent, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		return Texture;
	}

	[[nodiscard]] static UVoxelLandSurfaceMaterial* MakeSurface(const FColor Color, const int32 SourceExtent = Extent)
	{
		UVoxelLandSurfaceMaterial* Surface = NewObject<UVoxelLandSurfaceMaterial>();
		Surface->BaseColor = MakeSource(Color, true, SourceExtent);
		Surface->Normal = MakeSource(FColor(128, 128, 255), false, SourceExtent);
		Surface->ORMH = MakeSource(FColor(255, 128, 0, Height), false, SourceExtent);
		return Surface;
	}

	[[nodiscard]] static bool SliceStartsWith(UTexture2DArray& Array, const int32 Index, const FColor Color)
	{
		const FTextureSource::FMipLock Mip(FTextureSource::ELockState::ReadOnly, &Array.Source, 0);
		if (!Mip.IsValid())
		{
			return false;
		}
		const FColor* Pixels = static_cast<const FColor*>(Mip.GetRawData());
		return Pixels[Index * Extent * Extent] == Color;
	}
};

const FColor FVoxelLandMaterialPaletteFixture::AlbedoA(255, 0, 0);
const FColor FVoxelLandMaterialPaletteFixture::AlbedoB(0, 255, 0);

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandMaterialPaletteBakeTest, "VoxelLand.Materials.Palette.Bake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandMaterialPaletteBakeTest::RunTest(const FString&)
{
	UVoxelLandMaterialPalette* Palette = NewObject<UVoxelLandMaterialPalette>();
	UVoxelLandSurfaceMaterial* First =
		FVoxelLandMaterialPaletteFixture::MakeSurface(FVoxelLandMaterialPaletteFixture::AlbedoA);
	UVoxelLandSurfaceMaterial* Second =
		FVoxelLandMaterialPaletteFixture::MakeSurface(FVoxelLandMaterialPaletteFixture::AlbedoB);
	Palette->Surfaces = {First, Second};
	UVoxelLandSurfaceMaterial* Duplicate = DuplicateObject<UVoxelLandSurfaceMaterial>(First, GetTransientPackage());
	TestTrue(
		TEXT("New assets have persistent nonempty IDs"), First->SurfaceId.IsValid() && Second->SurfaceId.IsValid());
	TestNotEqual(TEXT("Duplicate is a new definition"), Duplicate->SurfaceId, First->SurfaceId);

	FText Error;
	if (!TestTrue(TEXT("Two-slot palette bakes"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("Published resources validate"), Palette->ValidateBake(Error));
	TestTrue(TEXT("New indexed bake has a matching single-surface master"), Palette->HasSingleSurfaceBake());
	TestFalse(TEXT("New bake is current"), Palette->IsBakeStale());
	if (FApp::CanEverRender() && !GUsingNullRHI)
	{
		for (UMaterialInterface* Master : {Palette->MasterMaterial.Get(), Palette->SingleSurfaceMaster.Get()})
		{
			if (Master)
			{
				Master->GetMaterial()->CacheShaders(EMaterialShaderPrecompileMode::Default);
			}
		}
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		for (UMaterialInterface* Master : {Palette->MasterMaterial.Get(), Palette->SingleSurfaceMaster.Get()})
		{
			const FMaterialResource* Resource =
				Master ? Master->GetMaterial()->GetMaterialResource(GMaxRHIShaderPlatform) : nullptr;
			if (TestNotNull(TEXT("Baked variant has an active shader resource"), Resource))
			{
				for (const FString& ShaderError : Resource->GetCompileErrors())
				{
					AddError(ShaderError);
				}
				TestTrue(
					TEXT("The active variant's shader map is complete"), Resource->IsGameThreadShaderMapComplete());
			}
		}
	}
	TestTrue(TEXT("A new bake emits masked blend and single-surface masters"),
		Palette->MasterMaterial && Palette->MasterMaterial->GetBlendMode() == BLEND_Masked
			&& Palette->SingleSurfaceMaster && Palette->SingleSurfaceMaster->GetBlendMode() == BLEND_Masked);
	TestEqual(TEXT("Slot zero is the first surface"), Palette->BakedSlots[0].SurfaceId, First->SurfaceId);
	TestTrue(TEXT("Albedo slices follow ordered IDs"),
		FVoxelLandMaterialPaletteFixture::SliceStartsWith(
			*Palette->BaseColorArray, 0, FVoxelLandMaterialPaletteFixture::AlbedoA)
			&& FVoxelLandMaterialPaletteFixture::SliceStartsWith(
				*Palette->BaseColorArray, 1, FVoxelLandMaterialPaletteFixture::AlbedoB));
	TestTrue(TEXT("ORMH contains original linear channels including alpha"),
		FVoxelLandMaterialPaletteFixture::SliceStartsWith(
			*Palette->ORMHArray, 1, FColor(255, 128, 0, FVoxelLandMaterialPaletteFixture::Height)));
	TestEqual(TEXT("Normal array declares normal compression"), Palette->NormalArray->CompressionSettings,
		TEnumAsByte<TextureCompressionSettings>(TC_Normalmap));
	TestTrue(TEXT("Only Base Color is sRGB"),
		Palette->BaseColorArray->SRGB && !Palette->NormalArray->SRGB && !Palette->ORMHArray->SRGB);
	TestTrue(TEXT("ORMH requests retained alpha"),
		Palette->ORMHArray->CompressionForceAlpha && !Palette->ORMHArray->CompressionNoAlpha);
	TestTrue(TEXT("Arrays belong to the palette package"), Palette->ORMHArray->GetOuter() == Palette);

	const FGuid InitialLayout = Palette->LayoutIdentity;
	const FGuid InitialShading = Palette->ShadingIdentity;
	TestTrue(TEXT("Rebaking the same shader pair and inputs succeeds"),
		FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	TestEqual(TEXT("The same shader contract and inputs reproduce shading identity"), Palette->ShadingIdentity,
		InitialShading);
	First->TilePeriodCm *= 2.0;
	TestTrue(TEXT("Changing surface metadata requires rebaking"), Palette->IsBakeStale());
	TestTrue(TEXT("Last successful bake remains valid while stale"), Palette->ValidateBake(Error));
	TestTrue(TEXT("Shading-only rebake succeeds"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	TestEqual(TEXT("Shading-only rebake preserves layout ID"), Palette->LayoutIdentity, InitialLayout);
	TestNotEqual(TEXT("Shading-only rebake updates shading ID"), Palette->ShadingIdentity, InitialShading);

	Palette->Surfaces.Swap(0, 1);
	TestTrue(TEXT("Reordering requires rebaking"), Palette->IsBakeStale());
	TestTrue(TEXT("Reordered palette bakes"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	TestEqual(TEXT("Reordered palette changes fallback"), Palette->BakedSlots[0].SurfaceId, Second->SurfaceId);
	TestNotEqual(TEXT("Reordering updates the layout ID"), Palette->LayoutIdentity, InitialLayout);

	const UVoxelLandMaterialSetup* Legacy = NewObject<UVoxelLandMaterialSetup>();
	TestTrue(
		TEXT("Legacy setups opt out of palette path by default"), Legacy->Palette.IsNull() && Legacy->Rules.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandMaterialPaletteRejectionTest, "VoxelLand.Materials.Palette.Rejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandMaterialPaletteRejectionTest::RunTest(const FString&)
{
	UVoxelLandMaterialPalette* Palette = NewObject<UVoxelLandMaterialPalette>();
	FText Error;
	TestFalse(TEXT("Empty palette is rejected"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	Palette->Surfaces.Add(nullptr);
	TestFalse(TEXT("Missing fallback is rejected"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	TestTrue(TEXT("Missing fallback diagnostic identifies slot zero"), Error.ToString().Contains(TEXT("slot 0")));

	UVoxelLandSurfaceMaterial* Surface =
		FVoxelLandMaterialPaletteFixture::MakeSurface(FVoxelLandMaterialPaletteFixture::AlbedoA);
	Palette->Surfaces.Reset();
	for (int32 Slot = 0; Slot < UVoxelLandMaterialPalette::MaxSlots; ++Slot)
	{
		Palette->Surfaces.Add(DuplicateObject<UVoxelLandSurfaceMaterial>(Surface, GetTransientPackage()));
	}
	UVoxelLandSurfaceMaterial* Last = Palette->Surfaces.Last();
	Last->Tint = FLinearColor(0.125f, 0.25f, 0.75f);
	Last->TilePeriodCm = 480.0;
	Last->HeightBlendContrast = 0.625f;
	if (!TestTrue(TEXT("A full 128-slot palette bakes"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	const UTexture2DArray* InitialORMH = Palette->ORMHArray;
	const UMaterialInterface* InitialSingleSurface = Palette->SingleSurfaceMaster;
	UTexture2D* InitialMetadata = Palette->SlotMetadata;
	if (TestNotNull(TEXT("Indexed palette has baked slot metadata"), InitialMetadata))
	{
		const FTextureSource::FMipLock Mip(FTextureSource::ELockState::ReadOnly, &InitialMetadata->Source, 0);
		const FLinearColor* Texels = Mip.IsValid() ? static_cast<const FLinearColor*>(Mip.GetRawData()) : nullptr;
		if (TestNotNull(TEXT("Metadata source contains texels"), Texels))
		{
			const int32 HighSlot = UVoxelLandMaterialPalette::MaxSlots - 1;
			TestEqual(TEXT("Slot 127 stores its own RGB and contrast"), Texels[HighSlot],
				FLinearColor(Last->Tint.R, Last->Tint.G, Last->Tint.B, Last->HeightBlendContrast));
			TestEqual(TEXT("Slot 127 stores its own tile period"),
				Texels[UVoxelLandMaterialPalette::MaxSlots + HighSlot].R, static_cast<float>(Last->TilePeriodCm));
		}
	}
	const FGuid InitialLayout = Palette->LayoutIdentity;
	TestEqual(TEXT("Last slot is represented in source array"), Palette->ORMHArray->Source.GetNumSlices(),
		UVoxelLandMaterialPalette::MaxSlots);

	Palette->Surfaces.Add(Surface);
	TestFalse(TEXT("Slot 129 is rejected"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	Palette->Surfaces.Pop();
	const FGuid OriginalId = Last->SurfaceId;
	Last->SurfaceId = Palette->Surfaces[0]->SurfaceId;
	TestFalse(TEXT("Repeated surface IDs are rejected"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	Last->SurfaceId = OriginalId;

	const int32 CurrentAppearanceVersion = Palette->DerivedAppearanceVersion;
	Palette->DerivedAppearanceVersion = 0;
	TestTrue(TEXT("An older indexed bake needs new horizon data"), Palette->IsBakeStale());
	TestTrue(TEXT("The older indexed bake still renders"), Palette->ValidateBake(Error));
	Palette->DerivedAppearanceVersion = CurrentAppearanceVersion;

	UTexture2D* OriginalAlbedo = Last->BaseColor;
	Last->BaseColor = NewObject<UTexture2D>(Last);
	Last->BaseColor->Source.Init(OriginalAlbedo->Source.GetSizeX(), OriginalAlbedo->Source.GetSizeY(), 1, 1, TSF_G8);
	TestFalse(TEXT("A non-first incompatible albedo is rejected before macro sampling"),
		FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	Last->BaseColor = OriginalAlbedo;

	UTexture2D* OriginalNormal = Last->Normal;
	Last->Normal = FVoxelLandMaterialPaletteFixture::MakeSource(FColor(128, 128, 255), false, 8);
	TestFalse(TEXT("Mismatched dimensions are rejected"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	TestTrue(TEXT("Incompatible source diagnostics name the channel"), Error.ToString().Contains(TEXT("Normal")));
	Last->Normal = OriginalNormal;

	Last->ORMH = FVoxelLandMaterialPaletteFixture::MakeSource(FColor(255, 128, 0), false);
	TestFalse(
		TEXT("Unconfirmed opaque blend height is rejected"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	TestTrue(TEXT("Missing blend height identifies ORMH"), Error.ToString().Contains(TEXT("ORMH")));
	TestTrue(TEXT("Rejected bake retains the prior resources and layout"),
		Palette->ORMHArray == InitialORMH && Palette->SlotMetadata == InitialMetadata
			&& Palette->SingleSurfaceMaster == InitialSingleSurface && Palette->HasSingleSurfaceBake()
			&& Palette->LayoutIdentity == InitialLayout && Palette->ValidateBake(Error));

	Last->bAllowOpaqueBlendHeight = true;
	TestTrue(TEXT("Explicit constant full height is supported"), FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandMaterialPaletteSourceBudgetTest, "VoxelLand.Materials.Palette.SourceBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandMaterialPaletteSourceBudgetTest::RunTest(const FString&)
{
	constexpr int32 MaxSlots = FVoxelLandMaterialPaletteLimits::LegacySlots;
	constexpr int32 ArrayCount = 3;
	constexpr int64 ReferenceExtent = 1024;
	constexpr int64 OversizedExtent = 2048;
	constexpr int64 ReferenceBytes = ReferenceExtent * ReferenceExtent * sizeof(FColor);
	constexpr int64 OversizedBytes = OversizedExtent * OversizedExtent * sizeof(FColor);

	int64 UsedBytes = 0;
	for (int32 ArrayIndex = 0; ArrayIndex < ArrayCount; ++ArrayIndex)
	{
		TestTrue(TEXT("All three 32-slot 1024-square arrays fit"),
			FVoxelLandMaterialArrayBaker::TryAddSourceBytes(ReferenceBytes, MaxSlots, UsedBytes));
	}
	TestEqual(TEXT("A full 32-slot 1024-square palette reaches the source cap"), UsedBytes,
		FVoxelLandMaterialArrayBaker::MaxStagedSourceBytes);
	TestFalse(TEXT("A full 32-slot 2048-square array exceeds the cumulative limit"),
		FVoxelLandMaterialArrayBaker::TryAddSourceBytes(OversizedBytes, MaxSlots, UsedBytes));
	UsedBytes = 0;
	TestFalse(TEXT("Rejection also applies before staging the first oversized array"),
		FVoxelLandMaterialArrayBaker::TryAddSourceBytes(OversizedBytes, MaxSlots, UsedBytes));
	TestFalse(TEXT("Overflow-sized input is rejected before multiplication"),
		FVoxelLandMaterialArrayBaker::TryAddSourceBytes(MAX_int64, MaxSlots, UsedBytes));
	TestEqual(TEXT("Rejection does not consume staging budget"), UsedBytes, int64{0});

	constexpr int32 HalfSlots = MaxSlots / 2;
	TestTrue(TEXT("An individual 16-slot 2048-square array fits"),
		FVoxelLandMaterialArrayBaker::TryAddSourceBytes(OversizedBytes, HalfSlots, UsedBytes));
	TestFalse(TEXT("Two individually valid arrays can exceed the combined limit"),
		FVoxelLandMaterialArrayBaker::TryAddSourceBytes(OversizedBytes, HalfSlots, UsedBytes));
	TestEqual(TEXT("Rejection retains the first array's budget"), UsedBytes, OversizedBytes * HalfSlots);

	const struct
	{
		int32 SlotCount;
		int32 Extent;
	} ExactBudgetPalettes[] = {{MaxSlots, 1024}, {FVoxelLandMaterialPaletteLimits::MaxSlots, 512}};
	for (const auto& Fixture : ExactBudgetPalettes)
	{
		UVoxelLandMaterialPalette* Palette = NewObject<UVoxelLandMaterialPalette>();
		UVoxelLandSurfaceMaterial* Source =
			FVoxelLandMaterialPaletteFixture::MakeSurface(FColor::White, Fixture.Extent);
		// Source budget validation only inspects the first definition and the number of slices.
		Palette->Surfaces.Init(Source, Fixture.SlotCount);
		FText Error;
		if (!TestTrue(
				FString::Printf(TEXT("Preflight accepts %d slots with %d-square sources at the existing array cap"),
					Fixture.SlotCount, Fixture.Extent),
				FVoxelLandMaterialArrayBaker::ValidateSourceBudget(*Palette, Error)))
		{
			AddError(Error.ToString());
		}
	}
	return true;
}

#endif
