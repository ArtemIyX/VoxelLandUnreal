#include "VoxelLandDistantCoverageSnapshotBuilder.h"

#include "VoxelLandDistantCoverageRequest.h"
#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoverageInput.h"
#include "Data/Meshing/VoxelLandMeshData.h"
#include "Generation/DistantTerrain/VoxelLandDistantCoverage.h"
#include "Generation/DistantTerrain/VoxelLandDistantCoverageRaster.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

class FVoxelLandDistantCoverageSnapshotInternals final
{
public:
	static constexpr double MaxLogicalCm = double(int64{1} << 50);
	static constexpr double MaxExtentCm = 4000000.0;
	static constexpr int32 MinCellSizeCm = 1600;
	static constexpr int32 MaxDraws = 1024;
	static constexpr int32 MaxReadyPages = 1024;
	static constexpr int32 MaxTriangles = 1024 * 1024;

	static bool MakeFrame(const FVoxelLandDistantCoverageRequest& Request, FVoxelLandDistantCoverageRasterFrame& Out);
	static bool CollectForeground(const FVoxelLandDistantCoverageRequest& Request,
		FVoxelLandDistantCoverageSnapshot& Snapshot, TArray<uint8>& Cells, TFunctionRef<bool()> IsCancelled);
	static bool CollectDistant(const FVoxelLandDistantCoverageRequest& Request,
		const FVoxelLandDistantCoverageRasterFrame& Frame, TArray<uint8>& Cells, TFunctionRef<bool()> IsCancelled);

private:
	static bool IsBoundedPoint(const FVector2D& Point);
	static bool IntersectsFrame(
		const FVoxelLandDistantCoverageRasterFrame& Frame, const FVoxelLandDistantCoverageDraw& Draw);
	static FIntRect GetEnclosedCells(const FVoxelLandDistantCoverageRasterFrame& Frame, const FInt64Rect& Page);
	static void AddPage(const FIntRect& Cells, int32 Stride, TArrayView<int32> Differences);
};

static_assert(FVoxelLandDistantCoverageSnapshotBuilder::MaxAxis <= FVoxelLandDistantCoverage::MaxAxis);

bool FVoxelLandDistantCoverageSnapshotInternals::IsBoundedPoint(const FVector2D& Point)
{
	return FMath::Abs(Point.X) <= MaxLogicalCm && FMath::Abs(Point.Y) <= MaxLogicalCm;
}

bool FVoxelLandDistantCoverageSnapshotInternals::MakeFrame(
	const FVoxelLandDistantCoverageRequest& Request, FVoxelLandDistantCoverageRasterFrame& Out)
{
	const double GuardCm = FMath::Max(Request.CoarseGuardCm, Request.FadeWidthCm);
	const double ExtentCm = Request.NearRadiusCm + GuardCm;
	if (!FMath::IsFinite(ExtentCm) || Request.NearRadiusCm <= 0.0 || Request.CoarseGuardCm < 0
		|| Request.FadeWidthCm < 0 || ExtentCm > MaxExtentCm || !IsBoundedPoint(Request.LogicalViewCm))
	{
		return false;
	}

	const FVector2D ViewMin = Request.LogicalViewCm - FVector2D(ExtentCm);
	int32 CellSizeCm = MinCellSizeCm;
	int32 Axis = FMath::CeilToInt((2.0 * ExtentCm) / CellSizeCm) + 1;
	while (Axis > FVoxelLandDistantCoverageSnapshotBuilder::MaxAxis)
	{
		CellSizeCm *= 2;
		Axis = FMath::CeilToInt((2.0 * ExtentCm) / CellSizeCm) + 1;
	}
	const FVector2D Origin(FMath::FloorToDouble(ViewMin.X / CellSizeCm) * CellSizeCm,
		FMath::FloorToDouble(ViewMin.Y / CellSizeCm) * CellSizeCm);
	const FVector2D End = Origin + FVector2D(double(Axis) * CellSizeCm);
	if (!IsBoundedPoint(Origin) || !IsBoundedPoint(End))
	{
		return false;
	}

	Out.LogicalOriginCm = Origin;
	Out.Size = FIntPoint(Axis, Axis);
	Out.CellSizeCm = CellSizeCm;
	return true;
}

bool FVoxelLandDistantCoverageSnapshotInternals::IntersectsFrame(
	const FVoxelLandDistantCoverageRasterFrame& Frame, const FVoxelLandDistantCoverageDraw& Draw)
{
	if (!Draw.Terrain || Draw.Terrain->Indices.IsEmpty() || !Draw.Terrain->Bounds.IsValid)
	{
		return false;
	}
	const FBox3f& Bounds = Draw.Terrain->Bounds;
	const FVector2D Origin = Draw.LogicalOriginCm - Frame.LogicalOriginCm;
	const FVector2D Min = Origin + FVector2D(Bounds.Min.X, Bounds.Min.Y);
	const FVector2D Max = Origin + FVector2D(Bounds.Max.X, Bounds.Max.Y);
	return Max.X > 0.0 && Max.Y > 0.0 && Min.X < double(Frame.Size.X) * Frame.CellSizeCm
		&& Min.Y < double(Frame.Size.Y) * Frame.CellSizeCm;
}

bool FVoxelLandDistantCoverageSnapshotInternals::CollectForeground(const FVoxelLandDistantCoverageRequest& Request,
	FVoxelLandDistantCoverageSnapshot& Snapshot, TArray<uint8>& Cells, TFunctionRef<bool()> IsCancelled)
{
	const FVoxelLandDistantCoverageRasterFrame& Frame = Snapshot.Frame;
	Cells.Init(0, Frame.Size.X * Frame.Size.Y);
	const int32 DrawCount = FMath::Min(Request.ForegroundDraws.Num(), MaxDraws);
	Snapshot.UnprovedForegroundDraws = Request.ForegroundDraws.Num() - DrawCount;
	int32 RemainingTriangles = MaxTriangles;
	for (int32 Index = 0; Index < DrawCount; ++Index)
	{
		if (IsCancelled())
		{
			return false;
		}
		const FVoxelLandDistantCoverageDraw& Draw = Request.ForegroundDraws[Index];
		if (!IntersectsFrame(Frame, Draw))
		{
			continue;
		}
		const int32 TriangleCount = Draw.Terrain->Indices.Num() / 3;
		if (TriangleCount > RemainingTriangles)
		{
			++Snapshot.UnprovedForegroundDraws;
			continue;
		}
		RemainingTriangles -= TriangleCount;
		if (!FVoxelLandDistantCoverageRaster::Accumulate(Frame, Draw.LogicalOriginCm, *Draw.Terrain, Cells))
		{
			// Raster accumulation is transactional. Other draws can still prove coverage.
			++Snapshot.UnprovedForegroundDraws;
		}
	}
	FVoxelLandDistantCoverageRaster::Resolve(Cells);
	return true;
}

FIntRect FVoxelLandDistantCoverageSnapshotInternals::GetEnclosedCells(
	const FVoxelLandDistantCoverageRasterFrame& Frame, const FInt64Rect& Page)
{
	const FVector2D Min(static_cast<double>(Page.Min.X), static_cast<double>(Page.Min.Y));
	const FVector2D Max(static_cast<double>(Page.Max.X), static_cast<double>(Page.Max.Y));
	if (!IsBoundedPoint(Min) || !IsBoundedPoint(Max) || Page.Min.X >= Page.Max.X || Page.Min.Y >= Page.Max.Y)
	{
		return FIntRect(0, 0, 0, 0);
	}

	const FVector2D RelativeMin = (Min - Frame.LogicalOriginCm) / Frame.CellSizeCm;
	const FVector2D RelativeMax = (Max - Frame.LogicalOriginCm) / Frame.CellSizeCm;
	return FIntRect(FMath::CeilToInt(FMath::Clamp(RelativeMin.X, 0.0, double(Frame.Size.X))),
		FMath::CeilToInt(FMath::Clamp(RelativeMin.Y, 0.0, double(Frame.Size.Y))),
		FMath::FloorToInt(FMath::Clamp(RelativeMax.X, 0.0, double(Frame.Size.X))),
		FMath::FloorToInt(FMath::Clamp(RelativeMax.Y, 0.0, double(Frame.Size.Y))));
}

void FVoxelLandDistantCoverageSnapshotInternals::AddPage(
	const FIntRect& Cells, const int32 Stride, TArrayView<int32> Differences)
{
	if (Cells.Min.X >= Cells.Max.X || Cells.Min.Y >= Cells.Max.Y)
	{
		return;
	}
	const int32 RowStart = Cells.Min.Y * Stride;
	const int32 RowEnd = Cells.Max.Y * Stride;
	++Differences[Cells.Min.X + RowStart];
	--Differences[Cells.Max.X + RowStart];
	--Differences[Cells.Min.X + RowEnd];
	++Differences[Cells.Max.X + RowEnd];
}

bool FVoxelLandDistantCoverageSnapshotInternals::CollectDistant(const FVoxelLandDistantCoverageRequest& Request,
	const FVoxelLandDistantCoverageRasterFrame& Frame, TArray<uint8>& Cells, TFunctionRef<bool()> IsCancelled)
{
	// Rectangle differences keep work proportional to the frame plus accepted pages even if the ready pages overlap.
	const int32 Stride = Frame.Size.X + 1;
	TArray<int32> Differences;
	Differences.SetNumZeroed(Stride * (Frame.Size.Y + 1));
	const int32 PageCount = FMath::Min(Request.ReadyDistantPages.Num(), MaxReadyPages);
	for (int32 Index = 0; Index < PageCount; ++Index)
	{
		if (IsCancelled())
		{
			return false;
		}
		AddPage(GetEnclosedCells(Frame, Request.ReadyDistantPages[Index]), Stride, Differences);
	}

	Cells.SetNumUninitialized(Frame.Size.X * Frame.Size.Y);
	for (int32 Y = 0; Y < Frame.Size.Y; ++Y)
	{
		if (IsCancelled())
		{
			return false;
		}
		int32 RowSum = 0;
		for (int32 X = 0; X < Frame.Size.X; ++X)
		{
			const int32 Offset = X + Y * Stride;
			RowSum += Differences[Offset];
			Differences[Offset] = RowSum + (Y > 0 ? Differences[Offset - Stride] : 0);
			Cells[X + Y * Frame.Size.X] = Differences[Offset] > 0 ? 1 : 0;
		}
	}
	return true;
}

bool FVoxelLandDistantCoverageSnapshotBuilder::Build(const FVoxelLandDistantCoverageRequest& Request,
	FVoxelLandDistantCoverageSnapshot::FPtr& Out, TFunctionRef<bool()> IsCancelled)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_M17BuildCoverageSnapshot);
	using FInternals = FVoxelLandDistantCoverageSnapshotInternals;
	FVoxelLandDistantCoverageRasterFrame Frame;
	if (IsCancelled() || !FInternals::MakeFrame(Request, Frame))
	{
		return false;
	}

	TSharedRef<FVoxelLandDistantCoverageSnapshot, ESPMode::ThreadSafe> Snapshot =
		MakeShared<FVoxelLandDistantCoverageSnapshot, ESPMode::ThreadSafe>();
	Snapshot->Frame = Frame;
	Snapshot->Ticket = Request.Ticket;
	Snapshot->LogicalHeightRangeCm = Request.LogicalHeightRangeCm;
	TArray<uint8> Foreground;
	TArray<uint8> Distant;
	if (!FInternals::CollectForeground(Request, *Snapshot, Foreground, IsCancelled)
		|| !FInternals::CollectDistant(Request, Frame, Distant, IsCancelled) || IsCancelled())
	{
		return false;
	}

	const FVoxelLandDistantCoverageInput Input{Frame.Size, Frame.CellSizeCm, Request.FadeWidthCm, Foreground, Distant};
	if (!FVoxelLandDistantCoverage::Build(Input, Snapshot->Page) || IsCancelled())
	{
		return false;
	}
	Out = Snapshot;
	return true;
}
