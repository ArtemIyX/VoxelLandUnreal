#include "Generation/DistantTerrain/VoxelLandDistantCoverage.h"

#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoverageInput.h"
#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoveragePage.h"

bool FVoxelLandDistantCoverage::IsValid(const FVoxelLandDistantCoverageInput& Input)
{
	if (Input.Size.X < 1 || Input.Size.X > MaxAxis || Input.Size.Y < 1 || Input.Size.Y > MaxAxis || Input.CellSizeCm < 1
		|| Input.FadeWidthCm < 0)
	{
		return false;
	}
	const int32 Count = Input.Size.X * Input.Size.Y;
	return Input.Foreground.Num() == Count && Input.Distant.Num() == Count;
}

int32 FVoxelLandDistantCoverage::DistanceAt(
	TConstArrayView<int32> Distances, const FIntPoint Size, const FIntPoint Cell)
{
	if (Cell.X < 0 || Cell.Y < 0 || Cell.X >= Size.X || Cell.Y >= Size.Y)
	{
		return 0;
	}
	return Distances[Cell.X + Cell.Y * Size.X];
}

void FVoxelLandDistantCoverage::UpdateDistances(
	TArrayView<int32> Distances, const FIntPoint Size, const int32 Direction)
{
	for (int32 Row = 0; Row < Size.Y; ++Row)
	{
		const int32 Y = Direction > 0 ? Row : Size.Y - Row - 1;
		for (int32 Column = 0; Column < Size.X; ++Column)
		{
			const int32 X = Direction > 0 ? Column : Size.X - Column - 1;
			int32& Distance = Distances[X + Y * Size.X];
			const int32 Side = DistanceAt(Distances, Size, FIntPoint(X - Direction, Y));
			const int32 Across = DistanceAt(Distances, Size, FIntPoint(X, Y - Direction));
			const int32 DiagonalA = DistanceAt(Distances, Size, FIntPoint(X - 1, Y - Direction));
			const int32 DiagonalB = DistanceAt(Distances, Size, FIntPoint(X + 1, Y - Direction));
			Distance = FMath::Min(Distance, FMath::Min(Side, Across) + StraightStep);
			Distance = FMath::Min(Distance, FMath::Min(DiagonalA, DiagonalB) + DiagonalStep);
		}
	}
}

uint8 FVoxelLandDistantCoverage::ForegroundWeight(const FVoxelLandDistantCoverageInput& Input, const int32 Distance)
{
	if (Input.FadeWidthCm == 0)
	{
		return MAX_uint8;
	}

	// Approximate the distance to the uncovered cell's near edge, rather than its center.
	constexpr int64 TwiceStraightStep = 2 * StraightStep;
	const int64 TwiceDistance = 2ll * Distance - StraightStep;
	const int64 Numerator = FMath::Max<int64>(0, TwiceDistance) * Input.CellSizeCm * MAX_uint8;
	const int64 Denominator = TwiceStraightStep * Input.FadeWidthCm;
	return static_cast<uint8>(FMath::Min<int64>((Numerator + Denominator / 2) / Denominator, MAX_uint8));
}

bool FVoxelLandDistantCoverage::Build(
	const FVoxelLandDistantCoverageInput& Input, FVoxelLandDistantCoveragePage& OutPage)
{
	if (!IsValid(Input))
	{
		return false;
	}

	const int32 Count = Input.Foreground.Num();
	TArray<int32> Distances;
	Distances.SetNumUninitialized(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Distances[Index] = Input.Foreground[Index] != 0 ? UnknownDistance : 0;
	}
	UpdateDistances(Distances, Input.Size, 1);
	UpdateDistances(Distances, Input.Size, -1);

	FVoxelLandDistantCoveragePage Page;
	Page.Size = Input.Size;
	Page.Cells.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const bool bHasForeground = Input.Foreground[Index] != 0;
		const bool bHasDistant = Input.Distant[Index] != 0;
		const bool bCanFade = bHasForeground && bHasDistant;
		const uint8 Foreground = bCanFade ? ForegroundWeight(Input, Distances[Index]) : MAX_uint8;
		const uint8 Distant = bCanFade ? static_cast<uint8>(MAX_uint8 - Foreground) : (bHasDistant ? MAX_uint8 : 0);
		Page.Cells.Emplace(Foreground, Distant, bHasForeground ? MAX_uint8 : 0, bHasDistant ? MAX_uint8 : 0);
	}
	OutPage = MoveTemp(Page);
	return true;
}

bool FVoxelLandDistantCoverage::IsOpaqueForeground(const FVoxelLandDistantCoveragePage& Page, const FIntRect& Cells)
{
	if (Cells.Min.X < 0 || Cells.Min.Y < 0 || Cells.Max.X > Page.Size.X || Cells.Max.Y > Page.Size.Y
		|| Cells.Min.X >= Cells.Max.X || Cells.Min.Y >= Cells.Max.Y || Page.Size.X < 1 || Page.Size.X > MaxAxis
		|| Page.Size.Y < 1 || Page.Size.Y > MaxAxis || Page.Cells.Num() != Page.Size.X * Page.Size.Y)
	{
		return false;
	}
	for (int32 Y = Cells.Min.Y; Y < Cells.Max.Y; ++Y)
	{
		for (int32 X = Cells.Min.X; X < Cells.Max.X; ++X)
		{
			const FColor Cell = Page.Cells[X + Y * Page.Size.X];
			if (Cell.R != MAX_uint8 || Cell.B != MAX_uint8 || Cell.A != MAX_uint8)
			{
				return false;
			}
		}
	}
	return true;
}
