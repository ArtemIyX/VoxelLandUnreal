#if !UE_SERVER
#include "VoxelLandDistantRenderPages.h"

#include "Data/DistantTerrain/VoxelLandDistantTileAppearance.h"
#include "Engine/Texture2D.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "TextureResource.h"

int64 FVoxelLandDistantRenderPages::EstimateBytes(
	const FVoxelLandDistantTileGeometry& Geometry, const bool bHasAppearance)
{
	using FLayout = FVoxelLandDistantTileRenderData;
	const int64 Count = Geometry.EncodedHeights.Num();
	const int64 Rim = Geometry.Rim.IsEmpty() ? 0
											 : FMath::Max(Geometry.GetCoreWidth() - 1, Geometry.GetCoreHeight() - 1)
												   * FLayout::StitchPageRows;
	return Count * sizeof(uint16) + (bHasAppearance ? Count * sizeof(FColor) : 0)
		 + Rim * (sizeof(uint16) + sizeof(float));
}

UTexture2D* FVoxelLandDistantRenderPages::Upload(
	const FIntPoint Size, const EPixelFormat Format, const TConstArrayView<uint8> Bytes)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantPageUpload);
	UTexture2D* Texture = UTexture2D::CreateTransient(Size.X, Size.Y, Format);
	FTexturePlatformData* Platform = Texture ? Texture->GetPlatformData() : nullptr;
	if (!Platform || Platform->Mips.Num() != 1 || Platform->Mips[0].BulkData.GetBulkDataSize() != Bytes.Num())
	{
		return nullptr;
	}
	Texture->SRGB = false;
	Texture->NeverStream = true;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	FTexture2DMipMap& Mip = Platform->Mips[0];
	void* Destination = Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Destination, Bytes.GetData(), Bytes.Num());
	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

bool FVoxelLandDistantRenderPages::BuildStitches(
	const FVoxelLandDistantTileGeometry& Geometry, FVoxelLandDistantTileRenderData& Out)
{
	using FLayout = FVoxelLandDistantTileRenderData;
	if (Geometry.Rim.IsEmpty())
	{
		return true;
	}
	const int32 Width = FMath::Max(Out.Cells.X, Out.Cells.Y);
	const FIntPoint Size(Width, FLayout::StitchPageRows);
	TArray<uint16> Heights;
	TArray<float> Fractions;
	Heights.Init(0, Size.X * Size.Y);
	Fractions.Init(0.5f, Heights.Num());

	constexpr EVoxelLandDistantTileEdge Edges[] = {EVoxelLandDistantTileEdge::NegativeX,
		EVoxelLandDistantTileEdge::PositiveX, EVoxelLandDistantTileEdge::NegativeY,
		EVoxelLandDistantTileEdge::PositiveY};
	for (int32 Row = 0; Row < FLayout::StitchPageRows; ++Row)
	{
		if (!EnumHasAnyFlags(Geometry.Request.FinerEdges, Edges[Row]))
		{
			continue;
		}
		Out.StitchedEdges |= static_cast<uint8>(1 << Row);
		const bool bIsXEdge = Row < 2;
		const int32 Cells = bIsXEdge ? Out.Cells.Y : Out.Cells.X;
		for (int32 Cell = 0; Cell < Cells; ++Cell)
		{
			const int32 X = bIsXEdge ? (Row == 0 ? 0 : Out.Cells.X) : Cell;
			const int32 Y = bIsXEdge ? Cell : (Row == 2 ? 0 : Out.Cells.Y);
			const int32 A = Geometry.GetCoreIndex(X, Y);
			const int32 StitchIndex = Row * Width + Cell;
			// With no finer sample, collapse the extra vertex to the real endpoint.
			Heights[StitchIndex] = Geometry.EncodedHeights[A];
			Fractions[StitchIndex] = 0.0f;
		}
	}

	for (const FVoxelLandDistantTileRimSample& Rim : Geometry.Rim)
	{
		const int32 Row = FMath::CountTrailingZeros(static_cast<uint32>(Rim.Edge));
		if (Row >= FLayout::StitchPageRows || Rim.CellAlongEdge < 0 || Rim.CellAlongEdge >= Width)
		{
			return false;
		}
		const bool bIsXEdge = Row < 2;
		const TArray<int64>& Axis = bIsXEdge ? Geometry.AxisY : Geometry.AxisX;
		const int32 Start = Rim.CellAlongEdge + FVoxelLandDistantTileGeometry::HaloWidth;
		if (!Axis.IsValidIndex(Start + 1) || Axis[Start + 1] <= Axis[Start])
		{
			return false;
		}
		const int64 Point = bIsXEdge ? Rim.PointCm.Y : Rim.PointCm.X;
		const float Fraction = float(double(Point - Axis[Start]) / double(Axis[Start + 1] - Axis[Start]));
		if (!(Fraction > 0.0f && Fraction < 1.0f))
		{
			return false;
		}
		const int32 Index = Row * Width + Rim.CellAlongEdge;
		Heights[Index] = Rim.EncodedHeight;
		Fractions[Index] = Fraction;
	}

	bool bHasNonMidpoint = false;
	for (const float Fraction : Fractions)
	{
		bHasNonMidpoint |= Fraction != 0.5f;
	}
	Out.StitchedHeightPage = Upload(Size, PF_G16,
		MakeArrayView(reinterpret_cast<const uint8*>(Heights.GetData()), Heights.Num() * int32(sizeof(uint16))));
	if (bHasNonMidpoint)
	{
		Out.StitchedFractionPage = Upload(Size, PF_R32_FLOAT,
			MakeArrayView(reinterpret_cast<const uint8*>(Fractions.GetData()), Fractions.Num() * int32(sizeof(float))));
	}
	return Out.StitchedHeightPage && (!bHasNonMidpoint || Out.StitchedFractionPage);
}

void FVoxelLandDistantRenderPages::BuildMacro(
	const FVoxelLandDistantTileAppearance& Appearance, FVoxelLandDistantTileRenderData& Out)
{
	if (Appearance.Page.IsEmpty() || Appearance.MacroColors.IsEmpty())
	{
		return;
	}

	TArray<FColor> Pixels;
	Pixels.Reserve(Appearance.Page.Num());
	for (const FVoxelLandMaterialBlend& Blend : Appearance.Page)
	{
		FLinearColor Value = FLinearColor::Transparent;
		uint32 Sum = 0;
		for (int32 Layer = 0; Layer < FVoxelLandMaterialBlend::LayerCount; ++Layer)
		{
			const uint8 Weight = Blend.Weights[Layer];
			if (Weight == 0)
			{
				continue;
			}
			const uint8 Slot = Appearance.MacroColors.IsValidIndex(Blend.Slots[Layer]) ? Blend.Slots[Layer] : 0;
			Value += Appearance.MacroColors[Slot] * float(Weight);
			Sum += Weight;
		}
		Pixels.Add((Sum == 0 ? Appearance.MacroColors[0] : Value / float(Sum)).ToFColor(false));
	}

	bool bUniform = true;
	for (const FColor& Pixel : Pixels)
	{
		bUniform &= Pixel == Pixels[0];
	}
	if (bUniform)
	{
		Out.MacroTint = Pixels[0].ReinterpretAsLinear();
		return;
	}
	const FIntPoint HaloSize = Out.Cells + FIntPoint(3, 3);
	Out.MacroColorPage = Upload(HaloSize, PF_B8G8R8A8,
		MakeArrayView(reinterpret_cast<const uint8*>(Pixels.GetData()), Pixels.Num() * int32(sizeof(FColor))));
}

bool FVoxelLandDistantRenderPages::Build(const FVoxelLandDistantTileGeometry& Geometry,
	const FVoxelLandDistantTileAppearance* Appearance, const double OriginZ, FVoxelLandDistantTileRenderData& Out)
{
	check(IsInGameThread());
	const int32 X = Geometry.GetCoreWidth();
	const int32 Y = Geometry.GetCoreHeight();
	if (X < 2 || Y < 2 || Geometry.EncodedHeights.Num() != (X + 2) * (Y + 2))
	{
		return false;
	}

	const TArray<int64>& AxisX = Geometry.AxisX;
	const TArray<int64>& AxisY = Geometry.AxisY;
	Out.Cells = FIntPoint(X - 1, Y - 1);
	Out.SizeCm = FVector2D(double(AxisX[X] - AxisX[1]), double(AxisY[Y] - AxisY[1]));
	Out.NominalSpacingCm =
		FVector2D(X > 2 ? double(Geometry.SpacingCm) : 0.0, Y > 2 ? double(Geometry.SpacingCm) : 0.0);
	Out.FirstInteriorOffsetCm = FVector2D(double(AxisX[2] - AxisX[1]), double(AxisY[2] - AxisY[1]));
	Out.LowHaloDistanceCm = FVector2D(double(AxisX[1] - AxisX[0]), double(AxisY[1] - AxisY[0]));
	Out.HighHaloDistanceCm = FVector2D(double(AxisX[X + 1] - AxisX[X]), double(AxisY[Y + 1] - AxisY[Y]));
	const double Offset = Geometry.Encoding.DecodeCm(0);
	// Keep the coarse backing behind the foreground across the R16 quantization range.
	const double PresentationOriginZ = OriginZ + BackingInsetCm;
	Out.HeightDecodeCm = FVector2D(Offset - PresentationOriginZ, Geometry.Encoding.DecodeCm(MAX_uint16) - Offset);
	Out.LocalHeightBoundsCm =
		FVector2D(Geometry.MinHeightCm - PresentationOriginZ, Geometry.MaxHeightCm - PresentationOriginZ);
	const FIntPoint PageSize(X + 2, Y + 2);
	Out.HeightPage = Upload(PageSize, PF_G16,
		MakeArrayView(reinterpret_cast<const uint8*>(Geometry.EncodedHeights.GetData()),
			Geometry.EncodedHeights.Num() * int32(sizeof(uint16))));
	if (!Out.HeightPage || !BuildStitches(Geometry, Out))
	{
		return false;
	}
	if (Appearance && Appearance->Page.Num() == Geometry.EncodedHeights.Num())
	{
		BuildMacro(*Appearance, Out);
	}
	return true;
}
#endif
