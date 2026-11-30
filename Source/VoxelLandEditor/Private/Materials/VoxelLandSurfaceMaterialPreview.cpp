#include "Materials/VoxelLandSurfaceMaterialPreview.h"
#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Data/Assets/Materials/VoxelLandSurfaceSourceTextures.h"
#include "Graph/Preview/VoxelLandPreviewScene.h"
#include "Graph/Preview/VoxelLandPreviewViewport.h"
#include "Materials/VoxelLandMaterialPaletteBaker.h"
#include "Rendering/Components/VoxelLandChunkComponent.h"
#include "Rendering/Materials/VoxelLandTerrainMaterial.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "RHI.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelLandSurfaceMaterialPreview"

class SVoxelLandSurfaceBakePreview final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelLandSurfaceBakePreview) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&) {}

	[[nodiscard]] bool Initialize(const UVoxelLandSurfaceMaterial& Surface, FText& Error)
	{
		FVoxelLandSurfaceSourceTextures Textures;
		if (!Surface.ResolveSourceTextures(Textures, Error, false) || !IsValid(Textures.BaseColor)
			|| !IsValid(Textures.Normal) || !IsValid(Textures.ORMH))
		{
			if (Error.IsEmpty())
			{
				Error = LOCTEXT("MissingTextures", "Preview requires a complete set of source textures.");
			}
			return false;
		}

		const TStrongObjectPtr<UTexture2D> SourceColor(Textures.BaseColor);
		const TStrongObjectPtr<UTexture2D> SourceNormal(Textures.Normal);
		const TStrongObjectPtr<UTexture2D> SourceORMH(Textures.ORMH);
		BaseColor = Downsample(*SourceColor, false);
		Normal = Downsample(*SourceNormal, false);
		ORMH = Downsample(*SourceORMH, false);
		Height = Downsample(*SourceORMH, true);
		if (!BaseColor || !Normal || !ORMH || !Height)
		{
			Error = LOCTEXT("UnreadablePreview", "The preview could not read the BGRA8 source top mip.");
			return false;
		}
		if (!MakeSlopeScene(Surface, Error))
		{
			return false;
		}

		ConfigureBrush(BaseColorBrush, *BaseColor);
		ConfigureBrush(NormalBrush, *Normal);
		ConfigureBrush(ORMHBrush, *ORMH);
		ConfigureBrush(HeightBrush, *Height);
		TSharedPtr<SVoxelLandPreviewViewport> Viewport;
		ChildSlot[SNew(SVerticalBox)
				  + SVerticalBox::Slot().AutoHeight().Padding(
					  6.0f)[SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(
								3.0f)[MakeTile(LOCTEXT("BaseColor", "Base Color"), BaseColorBrush)]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(
								3.0f)[MakeTile(LOCTEXT("Normal", "Normal"), NormalBrush)]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(
								3.0f)[MakeTile(LOCTEXT("ORMH", "Occlusion · Roughness · Metallic"), ORMHBrush)]
							+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(
								3.0f)[MakeTile(LOCTEXT("Height", "Blend Height"), HeightBrush)]]
				  + SVerticalBox::Slot().AutoHeight().Padding(
					  6.0f)[SNew(STextBlock).Text(GetWrapStatus()).AutoWrapText(true)]
				  + SVerticalBox::Slot().FillHeight(1.0f).Padding(
					  6.0f)[SAssignNew(Viewport, SVoxelLandPreviewViewport).Scene(Scene)]];
		Viewport->SetTerrainBounds(SlopeBounds);
		Viewport->FrameTerrain();
		return true;
	}

private:
	static constexpr int32 PreviewTextureExtent = 256;

	static TStrongObjectPtr<UTexture2D> Downsample(UTexture2D& Texture, const bool bHeight)
	{
		const int64 InWidth = Texture.Source.GetSizeX();
		const int64 InHeight = Texture.Source.GetSizeY();
		if (!Texture.Source.IsValid() || Texture.Source.GetFormat() != TSF_BGRA8 || Texture.Source.GetNumBlocks() != 1
			|| Texture.Source.GetNumLayers() != 1 || Texture.Source.GetNumSlices() != 1
			|| Texture.Source.GetNumMips() != 1 || InWidth <= 0 || InHeight <= 0
			|| InWidth > FVoxelLandSurfaceBakeSpec::MaxExtent || InHeight > FVoxelLandSurfaceBakeSpec::MaxExtent)
		{
			return {};
		}
		const FTextureSource::FMipLock Mip(FTextureSource::ELockState::ReadOnly, &Texture.Source, 0);
		if (!Mip.IsValid())
		{
			return {};
		}
		const FColor* Source = static_cast<const FColor*>(Mip.GetRawData());
		const int32 PreviewWidth = FMath::Min(static_cast<int32>(InWidth), PreviewTextureExtent);
		const int32 PreviewHeight = FMath::Min(static_cast<int32>(InHeight), PreviewTextureExtent);
		TArray<FColor> Pixels;
		Pixels.Reserve(PreviewWidth * PreviewHeight);
		for (int32 Y = 0; Y < PreviewHeight; ++Y)
		{
			for (int32 X = 0; X < PreviewWidth; ++X)
			{
				const int64 SourceX = (2 * X + 1) * InWidth / (2 * PreviewWidth);
				const int64 SourceY = (2 * Y + 1) * InHeight / (2 * PreviewHeight);
				const FColor Pixel = Source[SourceX + SourceY * InWidth];
				Pixels.Add(bHeight ? FColor(Pixel.A, Pixel.A, Pixel.A) : Pixel);
			}
		}

		TStrongObjectPtr<UTexture2D> Result(NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient));
		Result->PreEditChange(nullptr);
		Result->SRGB = !bHeight && Texture.SRGB;
		Result->AddressX = TA_Wrap;
		Result->AddressY = TA_Wrap;
		Result->MipGenSettings = TMGS_NoMipmaps;
		Result->CompressionSettings = bHeight ? TC_Grayscale : Texture.CompressionSettings.GetValue();
		Result->CompressionForceAlpha = !bHeight && Texture.CompressionForceAlpha;
		Result->Source.Init(
			PreviewWidth, PreviewHeight, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Result->PostEditChange();
		return Result;
	}

	[[nodiscard]] bool MakeSlopeScene(const UVoxelLandSurfaceMaterial& Surface, FText& Error)
	{
		const TStrongObjectPtr<UVoxelLandSurfaceMaterial> Wrapper(
			NewObject<UVoxelLandSurfaceMaterial>(GetTransientPackage(), NAME_None, RF_Transient));
		Wrapper->BaseColor = BaseColor.Get();
		Wrapper->Normal = Normal.Get();
		Wrapper->ORMH = ORMH.Get();
		Wrapper->bAllowOpaqueBlendHeight = true;
		Wrapper->TilePeriodCm = Surface.TilePeriodCm;
		Wrapper->Tint = Surface.Tint;
		Wrapper->HeightBlendContrast = Surface.HeightBlendContrast;
		Palette.Reset(NewObject<UVoxelLandMaterialPalette>(GetTransientPackage(), NAME_None, RF_Transient));
		Palette->Surfaces.Add(Wrapper.Get());
		if (!FVoxelLandMaterialPaletteBaker::Bake(*Palette, Error))
		{
			return false;
		}
		UMaterialInstanceDynamic* Blend = FVoxelLandTerrainMaterial::CreateInstance(GetTransientPackage(), *Palette);
		if (!Blend)
		{
			Error = LOCTEXT("PreviewMaterial", "Could not bind the terrain preview material.");
			return false;
		}
		Blend->GetMaterial()->CacheShaders(EMaterialShaderPrecompileMode::Default);

		Scene = MakeShared<FVoxelLandPreviewScene>();
		UVoxelLandChunkComponent* Component =
			NewObject<UVoxelLandChunkComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		const TSharedRef<FVoxelLandMeshData, ESPMode::ThreadSafe> Mesh =
			MakeShared<FVoxelLandMeshData, ESPMode::ThreadSafe>();
		constexpr float Extent = 1800.0f;
		constexpr float Rise = 550.0f;
		const FVector3f Positions[] = {
			FVector3f(0, 0, 0), FVector3f(Extent, 0, Rise), FVector3f(Extent, Extent, Rise), FVector3f(0, Extent, 0)};
		for (const FVector3f& Position : Positions)
		{
			FVoxelLandMeshVertex& Vertex = Mesh->Vertices.AddDefaulted_GetRef();
			Vertex.Position = Position;
			Vertex.Normal = FVector3f(-Rise, 0, Extent).GetSafeNormal();
			Vertex.Tangent = FVector3f(Extent, 0, Rise).GetSafeNormal();
			Mesh->Bounds += Position;
			Mesh->MaterialBlend.AddDefaulted_GetRef().Weights[0] = FVoxelLandMaterialBlend::WeightSum;
		}
		Mesh->Indices = {0, 1, 2, 0, 2, 3};
		Component->SetMaterial(0, Blend);
		FVoxelLandTerrainMaterial::SetLogicalOrigin(*Component, FVector3d::ZeroVector);
		if (!Component->SetMesh(Mesh))
		{
			Error = LOCTEXT("PreviewMesh", "Could not stage the sloped terrain preview.");
			return false;
		}
		Scene->AddComponent(Component, FTransform::Identity);
		SlopeBounds = FBox(FVector(Mesh->Bounds.Min), FVector(Mesh->Bounds.Max));
		return true;
	}

	[[nodiscard]] FText GetWrapStatus() const
	{
		TArray<FString> Warnings;
		UTexture2D* const Channels[] = {BaseColor.Get(), Normal.Get(), ORMH.Get(), Height.Get()};
		const FText Names[] = {LOCTEXT("BaseColor", "Base Color"), LOCTEXT("Normal", "Normal"),
			LOCTEXT("PackedORMH", "Occlusion/Roughness/Metallic"), LOCTEXT("Height", "Blend Height")};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Channels); ++Index)
		{
			if (HasWrapDiscontinuity(*Channels[Index]))
			{
				Warnings.Add(Names[Index].ToString());
			}
		}
		return !Warnings.IsEmpty()
				 ? FText::Format(LOCTEXT("WrapWarning",
									 "Large changes at the repeat boundary in {0}. Review the repeated tiles."),
					   FText::FromString(FString::Join(Warnings, TEXT(", "))))
				 : LOCTEXT("WrapObserved", "Repeated channels above. The slope uses world-space terrain projection.");
	}

	[[nodiscard]] static bool HasWrapDiscontinuity(UTexture2D& Texture)
	{
		const FTextureSource::FMipLock Mip(FTextureSource::ELockState::ReadOnly, &Texture.Source, 0);
		const int32 ImageWidth = Texture.Source.GetSizeX();
		const int32 ImageHeight = Texture.Source.GetSizeY();
		if (!Mip.IsValid() || ImageWidth < 3 || ImageHeight < 3)
		{
			return false;
		}
		const FColor* Pixels = static_cast<const FColor*>(Mip.GetRawData());
		int32 Wrap = 0;
		int32 Nearby = 0;
		for (int32 Row = 0; Row < ImageHeight; ++Row)
		{
			const FColor* Scan = Pixels + Row * ImageWidth;
			Wrap += PixelDelta(Scan[0], Scan[ImageWidth - 1]);
			Nearby += PixelDelta(Scan[0], Scan[1]) + PixelDelta(Scan[ImageWidth - 1], Scan[ImageWidth - 2]);
		}
		for (int32 Column = 0; Column < ImageWidth; ++Column)
		{
			const FColor* Scan = Pixels + Column;
			Wrap += PixelDelta(Scan[0], Scan[(ImageHeight - 1) * ImageWidth]);
			Nearby += PixelDelta(Scan[0], Scan[ImageWidth])
					+ PixelDelta(Scan[(ImageHeight - 1) * ImageWidth], Scan[(ImageHeight - 2) * ImageWidth]);
		}
		return Wrap > FMath::Max(8 * (ImageWidth + ImageHeight), Nearby);
	}

	[[nodiscard]] static int32 PixelDelta(const FColor& A, const FColor& B)
	{
		return FMath::Max3(FMath::Abs(int32(A.R) - B.R), FMath::Abs(int32(A.G) - B.G), FMath::Abs(int32(A.B) - B.B));
	}

	static void ConfigureBrush(FSlateBrush& Brush, UTexture2D& Texture)
	{
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.Tiling = ESlateBrushTileType::Both;
		Brush.SetResourceObject(&Texture);
		Brush.SetImageSize(FVector2D(64.0, 64.0));
	}

	[[nodiscard]] static TSharedRef<SWidget> MakeTile(const FText& Label, const FSlateBrush& Brush)
	{
		return SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight().Padding(2.0f)[SNew(STextBlock).Text(Label)]
			 + SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(128.0f)[SNew(SImage).Image(&Brush)]];
	}

	TStrongObjectPtr<UTexture2D> BaseColor;
	TStrongObjectPtr<UTexture2D> Normal;
	TStrongObjectPtr<UTexture2D> ORMH;
	TStrongObjectPtr<UTexture2D> Height;
	TStrongObjectPtr<UVoxelLandMaterialPalette> Palette;
	TSharedPtr<FVoxelLandPreviewScene> Scene;
	FBox SlopeBounds = FBox(ForceInit);
	FSlateBrush BaseColorBrush;
	FSlateBrush NormalBrush;
	FSlateBrush ORMHBrush;
	FSlateBrush HeightBrush;
};

bool FVoxelLandSurfaceMaterialPreview::Open(const UVoxelLandSurfaceMaterial& Surface, FText& Error)
{
	if (!FSlateApplication::IsInitialized() || !FApp::CanEverRender() || GUsingNullRHI)
	{
		Error = LOCTEXT("NoPreviewRenderer", "Surface preview requires a rendering editor.");
		return false;
	}
	const TSharedRef<SVoxelLandSurfaceBakePreview> Preview = SNew(SVoxelLandSurfaceBakePreview);
	if (!Preview->Initialize(Surface, Error))
	{
		return false;
	}
	const TSharedRef<SWindow> Window = SNew(SWindow)
										   .Title(FText::Format(LOCTEXT("PreviewTitle", "Surface Preview · {0}"),
											   FText::FromString(Surface.GetName())))
										   .ClientSize(FVector2D(900.0, 640.0))[Preview];
	FSlateApplication::Get().AddWindow(Window);
	return true;
}

#undef LOCTEXT_NAMESPACE
