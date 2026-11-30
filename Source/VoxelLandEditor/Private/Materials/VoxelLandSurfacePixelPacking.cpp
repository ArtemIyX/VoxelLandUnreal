#include "Materials/VoxelLandSurfacePixelPacking.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterial.h"
#include "Materials/VoxelLandSurfaceBakeValidation.h"
#include "Materials/VoxelLandSurfaceCaptureOutput.h"
#include "Engine/Texture2D.h"

#define LOCTEXT_NAMESPACE "VoxelLandSurfacePixels"

class FVoxelLandSurfaceHeightReadback final
{
public:
	explicit FVoxelLandSurfaceHeightReadback(const UVoxelLandSurfaceMaterial& Surface)
		: Height(Surface.MaterialRecipe.HeightMode == EVoxelLandSurfaceHeightMode::Texture
					 ? Surface.MaterialRecipe.HeightTexture.LoadSynchronous()
					 : nullptr)
		, Constant(Surface.MaterialRecipe.ConstantHeight)
	{
	}

	[[nodiscard]] bool Validate(const UVoxelLandSurfaceMaterial& Surface, FText& Error) const
	{
		if (Surface.MaterialRecipe.HeightMode == EVoxelLandSurfaceHeightMode::Constant)
		{
			if (!FMath::IsFinite(Constant) || Constant < 0.0f || Constant > 1.0f
				|| (Quantize(Constant) == MAX_uint8 && !Surface.bAllowOpaqueBlendHeight))
			{
				Error = LOCTEXT("InvalidHeightConstant",
					"Set a finite height from 0 to 1 and explicitly confirm constant full height.");
				return false;
			}
			return true;
		}
		if (!Height || Height->SRGB || Height->VirtualTextureStreaming || !Height->Source.IsValid()
			|| Height->Source.GetNumBlocks() != 1 || Height->Source.GetNumLayers() != 1
			|| Height->Source.GetNumSlices() != 1
			|| (Height->Source.GetFormat() != TSF_G8 && Height->Source.GetFormat() != TSF_BGRA8)
			|| Height->Source.GetSizeX() <= 0 || Height->Source.GetSizeY() <= 0
			|| Height->Source.GetSizeX() > FVoxelLandSurfaceBakeSpec::MaxExtent
			|| Height->Source.GetSizeY() > FVoxelLandSurfaceBakeSpec::MaxExtent)
		{
			Error = LOCTEXT("InvalidHeightTexture",
				"Choose a readable linear non-virtual G8 or BGRA8 height texture up to 2048 pixels per axis.");
			return false;
		}
		return true;
	}

	[[nodiscard]] UTexture2D* GetTexture() const { return Height; }
	[[nodiscard]] uint8 GetConstant() const { return Quantize(Constant); }

	[[nodiscard]] uint8 Sample(const void* Pixels, const FIntPoint& Size, int32 X, int32 Y) const
	{
		if (!Pixels)
		{
			return GetConstant();
		}
		const int32 Width = Height->Source.GetSizeX();
		const int32 HeightInPixels = Height->Source.GetSizeY();
		const double U = (X + 0.5) * Width / Size.X - 0.5;
		const double V = (Y + 0.5) * HeightInPixels / Size.Y - 0.5;
		const int32 X0 = FMath::FloorToInt(U);
		const int32 Y0 = FMath::FloorToInt(V);
		const double A = FMath::Lerp(
			Read(Pixels, X0, Y0, Width, HeightInPixels), Read(Pixels, X0 + 1, Y0, Width, HeightInPixels), U - X0);
		const double B = FMath::Lerp(Read(Pixels, X0, Y0 + 1, Width, HeightInPixels),
			Read(Pixels, X0 + 1, Y0 + 1, Width, HeightInPixels), U - X0);
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(A, B, V - Y0)), 0, int32(MAX_uint8)));
	}

	[[nodiscard]] static uint8 Quantize(float Value)
	{
		return static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Value, 0.0f, 1.0f) * MAX_uint8));
	}

private:
	[[nodiscard]] double Read(const void* Pixels, int32 X, int32 Y, int32 Width, int32 HeightInPixels) const
	{
		const int32 Index = (X + Width) % Width + Width * ((Y + HeightInPixels) % HeightInPixels);
		return Height->Source.GetFormat() == TSF_G8 ? static_cast<const uint8*>(Pixels)[Index]
													: static_cast<const FColor*>(Pixels)[Index].R;
	}

	UTexture2D* Height = nullptr;
	const float Constant;
};

class FVoxelLandSurfacePixelConversion final
{
public:
	[[nodiscard]] static bool Prepare(
		const FVoxelLandSurfaceCaptureImage& Image, FIntPoint Size, bool bConnected, const TCHAR* Name, FText& Error)
	{
		if (!bConnected || (Image.Size == Size && Image.Pixels.Num() == Size.X * Size.Y))
		{
			return true;
		}
		Error = FText::Format(
			LOCTEXT("MissingImage", "{0} capture is missing or has an unexpected size."), FText::FromString(Name));
		return false;
	}

	[[nodiscard]] static bool ConvertBase(
		FVoxelLandSurfaceCaptureImage& Image, FIntPoint Size, bool bConnected, TFunctionRef<bool()> IsCancelled)
	{
		if (!bConnected)
		{
			Image.Pixels.Init(FColor::Black, Size.X * Size.Y);
			return true;
		}
		for (int32 Index = 0; Index < Image.Pixels.Num(); ++Index)
		{
			if (Index % Size.X == 0 && IsCancelled())
			{
				return false;
			}
			FColor& Pixel = Image.Pixels[Index];
			if (Image.bIsLinear)
			{
				Pixel = FLinearColor(Pixel.R / 255.0f, Pixel.G / 255.0f, Pixel.B / 255.0f).ToFColorSRGB();
			}
			Pixel.A = MAX_uint8;
		}
		return true;
	}

	[[nodiscard]] static bool ConvertNormal(FVoxelLandSurfaceCaptureImage& Image, FIntPoint Size, bool bConnected,
		TFunctionRef<bool()> IsCancelled, FText& Error)
	{
		if (!bConnected)
		{
			Image.Pixels.Init(FColor(128, 128, 255), Size.X * Size.Y);
			return true;
		}
		for (int32 Index = 0; Index < Image.Pixels.Num(); ++Index)
		{
			if (Index % Size.X == 0 && IsCancelled())
			{
				return false;
			}
			FColor& Pixel = Image.Pixels[Index];
			const FLinearColor Encoded = Image.bIsLinear
										   ? FLinearColor(Pixel.R / 255.0f, Pixel.G / 255.0f, Pixel.B / 255.0f)
										   : FLinearColor::FromSRGBColor(Pixel);
			const FVector3f Normal(Encoded.R * 2.0f - 1.0f, Encoded.G * 2.0f - 1.0f, Encoded.B * 2.0f - 1.0f);
			if (Normal.SizeSquared() < 0.01f || Normal.Z < -0.004f)
			{
				Error = LOCTEXT(
					"InvalidNormal", "Normal capture contains a zero vector or points below the tangent surface.");
				return false;
			}
			const FVector3f Unit = Normal.GetSafeNormal();
			Pixel = FColor(FVoxelLandSurfaceHeightReadback::Quantize(Unit.X * 0.5f + 0.5f),
				FVoxelLandSurfaceHeightReadback::Quantize(Unit.Y * 0.5f + 0.5f),
				FVoxelLandSurfaceHeightReadback::Quantize(Unit.Z * 0.5f + 0.5f));
		}
		return true;
	}

	[[nodiscard]] static uint8 ReadScalar(const FVoxelLandSurfaceCaptureImage& Image, int32 Index, uint8 Default)
	{
		if (Image.Pixels.IsEmpty())
		{
			return Default;
		}
		const FColor& Value = Image.Pixels[Index];
		return Image.bIsLinear ? Value.R
							   : FVoxelLandSurfaceHeightReadback::Quantize(FLinearColor::FromSRGBColor(Value).R);
	}

	[[nodiscard]] static bool PackORMH(const UVoxelLandSurfaceMaterial& Surface, FIntPoint Size,
		const FVoxelLandSurfaceCaptureOutput& Images, TArray<FColor>& Out, TFunctionRef<bool()> IsCancelled,
		FText& Error)
	{
		const FVoxelLandSurfaceHeightReadback Height(Surface);
		if (!Height.Validate(Surface, Error))
		{
			return false;
		}
		TUniquePtr<FTextureSource::FMipLock> Lock;
		if (UTexture2D* Texture = Height.GetTexture())
		{
			Lock = MakeUnique<FTextureSource::FMipLock>(FTextureSource::ELockState::ReadOnly, &Texture->Source, 0);
			if (!Lock->IsValid())
			{
				Error = LOCTEXT("UnreadableHeight", "Unable to read the top mip of the height source.");
				return false;
			}
		}
		const void* HeightData = Lock ? Lock->GetRawData() : nullptr;
		bool bAllFullHeight = true;
		Out.Reserve(Size.X * Size.Y);
		for (int32 Y = 0; Y < Size.Y; ++Y)
		{
			if (IsCancelled())
			{
				return false;
			}
			for (int32 X = 0; X < Size.X; ++X)
			{
				const int32 Index = X + Y * Size.X;
				const uint8 Alpha = Height.Sample(HeightData, Size, X, Y);
				bAllFullHeight &= Alpha == MAX_uint8;
				Out.Emplace(ReadScalar(Images.Occlusion, Index, 255), ReadScalar(Images.Roughness, Index, 128),
					ReadScalar(Images.Metallic, Index, 0), Alpha);
			}
		}
		if (bAllFullHeight && !Surface.bAllowOpaqueBlendHeight)
		{
			Error = LOCTEXT("FullHeight",
				"The height channel quantizes entirely to 255. Confirm constant full blend height to use it.");
			return false;
		}
		return true;
	}
};

bool FVoxelLandSurfacePixelPacking::ValidateHeight(const UVoxelLandSurfaceMaterial& Surface, FText& Error)
{
	return FVoxelLandSurfaceHeightReadback(Surface).Validate(Surface, Error);
}

bool FVoxelLandSurfacePixelPacking::Pack(const UVoxelLandSurfaceMaterial& Surface,
	const FVoxelLandSurfaceBakeValidation& Input, FVoxelLandSurfaceCaptureOutput& Images, TArray<FColor>& ORMH,
	TFunctionRef<bool()> IsCancelled, FText& Error)
{
	using FConversion = FVoxelLandSurfacePixelConversion;
	using EChannel = EVoxelLandSurfaceCaptureChannels;
	const bool bHasBase = EnumHasAnyFlags(Input.Channels, EChannel::BaseColor);
	const bool bHasNormal = EnumHasAnyFlags(Input.Channels, EChannel::Normal);
	const FIntPoint PackedSize = Input.Spec.ORMH.Size;
	if (!FConversion::Prepare(Images.BaseColor, Input.Spec.BaseColor.Size, bHasBase, TEXT("Base Color"), Error)
		|| !FConversion::Prepare(Images.Normal, Input.Spec.Normal.Size, bHasNormal, TEXT("Normal"), Error)
		|| !FConversion::Prepare(Images.Occlusion, PackedSize, EnumHasAnyFlags(Input.Channels, EChannel::Occlusion),
			TEXT("Ambient Occlusion"), Error)
		|| !FConversion::Prepare(Images.Roughness, PackedSize, EnumHasAnyFlags(Input.Channels, EChannel::Roughness),
			TEXT("Roughness"), Error)
		|| !FConversion::Prepare(
			Images.Metallic, PackedSize, EnumHasAnyFlags(Input.Channels, EChannel::Metallic), TEXT("Metallic"), Error))
	{
		return false;
	}
	if (!EnumHasAnyFlags(Input.Channels, EChannel::Occlusion))
	{
		Images.Occlusion.Pixels.Reset();
	}
	if (!EnumHasAnyFlags(Input.Channels, EChannel::Roughness))
	{
		Images.Roughness.Pixels.Reset();
	}
	if (!EnumHasAnyFlags(Input.Channels, EChannel::Metallic))
	{
		Images.Metallic.Pixels.Reset();
	}
	return FConversion::ConvertBase(Images.BaseColor, Input.Spec.BaseColor.Size, bHasBase, IsCancelled)
		&& FConversion::ConvertNormal(Images.Normal, Input.Spec.Normal.Size, bHasNormal, IsCancelled, Error)
		&& FConversion::PackORMH(Surface, PackedSize, Images, ORMH, IsCancelled, Error);
}

#undef LOCTEXT_NAMESPACE
