#pragma once

#include "CoreMinimal.h"

class UTexture2D;

// Pages are immutable while a published component uses them. XY is in the
// world axes and height values are relative to the component's placement Z.
struct FVoxelLandDistantTileRenderData
{
	static constexpr int32 MaxCellsPerAxis = 128;
	static constexpr int32 PageHalo = 1;
	static constexpr double UseNominalHaloDistance = -1.0;
	static constexpr uint8 West = 1 << 0;
	static constexpr uint8 East = 1 << 1;
	static constexpr uint8 South = 1 << 2;
	static constexpr uint8 North = 1 << 3;
	static constexpr uint8 AllEdges = West | East | South | North;
	static constexpr int32 StitchPageRows = 4;

	FIntPoint Cells = FIntPoint::ZeroValue;
	FVector2D SizeCm = FVector2D::ZeroVector;
	// Zero on an axis selects evenly spaced cells. A clipped axis specifies
	// its nominal spacing and distance from the start to the first interior sample.
	FVector2D NominalSpacingCm = FVector2D::ZeroVector;
	FVector2D FirstInteriorOffsetCm = FVector2D::ZeroVector;
	// Distances from the first/last core sample to the neighboring halo
	// sample on each axis. A clamped domain edge has distance zero.
	FVector2D LowHaloDistanceCm = FVector2D(UseNominalHaloDistance, UseNominalHaloDistance);
	FVector2D HighHaloDistanceCm = FVector2D(UseNominalHaloDistance, UseNominalHaloDistance);
	FVector2D HeightDecodeCm = FVector2D::ZeroVector;
	FVector2D LocalHeightBoundsCm = FVector2D::ZeroVector;
	FLinearColor MacroTint = FLinearColor::White;
	UTexture2D* HeightPage = nullptr;
	UTexture2D* MacroColorPage = nullptr;

	// Each active edge adds one vertex per cell interval. Supply its exact
	// canonical fine-rim heights in the corresponding row (west/east/south/
	// north), ordered by increasing Y or X. Rows are max(Cells.X, Cells.Y)
	// texels wide. Unused entries are ignored.
	UTexture2D* StitchedHeightPage = nullptr;
	// Optional PF_R32_FLOAT page in the same order. Values in (0,1) locate
	// exact fine-lattice samples in shortened edge intervals. Default is 0.5.
	UTexture2D* StitchedFractionPage = nullptr;
	uint8 StitchedEdges = 0;
};
