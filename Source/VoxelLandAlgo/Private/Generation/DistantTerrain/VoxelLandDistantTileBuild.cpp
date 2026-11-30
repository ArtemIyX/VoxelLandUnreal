#include "Generation/DistantTerrain/VoxelLandDistantTileBuild.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FVoxelLandDistantTileBuild::FVoxelLandDistantTileBuild(const FVoxelLandM4HeightGrid& Grid)
	: FiniteGrid(&Grid)
{
	Grid.GetBoundsCm(DomainMin.X, DomainMin.Y, DomainMax.X, DomainMax.Y);
	Grid.GetHeightRangeQ8(Encoding.MinQ8, Encoding.MaxQ8);
}

FVoxelLandDistantTileBuild::FVoxelLandDistantTileBuild(const FVoxelLandGenerator& Generator)
	: InfiniteGenerator(&Generator)
{
}

bool FVoxelLandDistantTileBuild::TryGetSpacing(const int32 BaseSpacingCm, const uint8 Lod, int64& Out)
{
	if (BaseSpacingCm <= 0 || Lod > FVoxelLandDistantTileRequest::MaxLod)
	{
		return false;
	}

	const int64 Spacing = static_cast<int64>(BaseSpacingCm) << Lod;
	if (Spacing > FVoxelLandDistantTileRequest::MaxSpacingCm)
	{
		return false;
	}
	Out = Spacing;
	return true;
}

bool FVoxelLandDistantTileBuild::TryGetOrigin(
	const FVoxelLandDistantTileKey& Key, const int64 Spacing, FInt64Point& Out)
{
	const int64 Span = Spacing * FVoxelLandDistantTileRequest::CellsPerAxis;
	const int64 MinTile = -(LogicalLimit - Spacing) / Span;
	const int64 MaxTile = (LogicalLimit - Spacing) / Span - 1;
	if (Key.Coordinate.X < MinTile || Key.Coordinate.X > MaxTile || Key.Coordinate.Y < MinTile
		|| Key.Coordinate.Y > MaxTile)
	{
		return false;
	}
	Out = FInt64Point(Key.Coordinate.X * Span, Key.Coordinate.Y * Span);
	return true;
}

int64 FVoxelLandDistantTileBuild::FloorDivide(const int64 Value, const int64 Divisor)
{
	return Value / Divisor - static_cast<int64>(Value % Divisor < 0);
}

FVoxelLandError FVoxelLandDistantTileBuild::Run(const FVoxelLandDistantTileRequest& Request,
	FVoxelLandDistantTileGeometry::FPtr& Out, TFunctionRef<bool()> IsCancelled) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantTileGeometry);
	if (IsCancelled())
	{
		return Cancelled();
	}
	const TSharedRef<FVoxelLandDistantTileGeometry, ESPMode::ThreadSafe> Tile =
		MakeShared<FVoxelLandDistantTileGeometry, ESPMode::ThreadSafe>();
	Tile->Request = Request;
	if (const FVoxelLandError Error = BuildLayout(*Tile))
	{
		return Error;
	}

	TArray<FInt64Vector> Locations;
	QueueSamples(*Tile, Locations);
	TArray<int32> Heights;
	if (const FVoxelLandError Error = Sample(Locations, Heights, IsCancelled))
	{
		return Error;
	}
	if (const FVoxelLandError Error = StoreSamples(*Tile, Locations, Heights, IsCancelled))
	{
		return Error;
	}
	if (IsCancelled())
	{
		return Cancelled();
	}
	Out = Tile;
	return {};
}

FVoxelLandError FVoxelLandDistantTileBuild::BuildLayout(FVoxelLandDistantTileGeometry& Tile) const
{
	const FVoxelLandDistantTileRequest& Request = Tile.Request;
	if (!TryGetSpacing(Request.BaseSpacingCm, Request.Key.Lod, Tile.SpacingCm)
		|| !TryGetOrigin(Request.Key, Tile.SpacingCm, Tile.NominalOriginCm) || Request.NormalStepCm <= 0
		|| Request.NormalStepCm > FVoxelLandDistantTileRequest::MaxSpacingCm
		|| EnumHasAnyFlags(Request.FinerEdges, ~EVoxelLandDistantTileEdge::All)
		|| (Request.Key.Lod == 0 && Request.FinerEdges != EVoxelLandDistantTileEdge::None))
	{
		return {
			EVoxelLandErrorCode::InvalidParameter, TEXT("Distant terrain tile lattice or edge topology is invalid.")};
	}
	if (DomainMin.X < -LogicalLimit || DomainMin.Y < -LogicalLimit || DomainMax.X > LogicalLimit
		|| DomainMax.Y > LogicalLimit)
	{
		return {EVoxelLandErrorCode::InvalidParameter,
			TEXT("Distant terrain source lies outside the logical coordinate range.")};
	}

	const int64 Span = Tile.SpacingCm * FVoxelLandDistantTileRequest::CellsPerAxis;
	const FInt64Point CoreMin(
		FMath::Max(Tile.NominalOriginCm.X, DomainMin.X), FMath::Max(Tile.NominalOriginCm.Y, DomainMin.Y));
	const FInt64Point CoreMax(
		FMath::Min(Tile.NominalOriginCm.X + Span, DomainMax.X), FMath::Min(Tile.NominalOriginCm.Y + Span, DomainMax.Y));
	if (CoreMin.X >= CoreMax.X || CoreMin.Y >= CoreMax.Y)
	{
		return {EVoxelLandErrorCode::InvalidContext,
			TEXT("Distant terrain tile does not intersect a positive-area height domain.")};
	}
	Tile.Encoding = Encoding;
	FillAxis(Tile.AxisX, CoreMin.X, CoreMax.X, DomainMin.X, DomainMax.X, Tile.SpacingCm);
	FillAxis(Tile.AxisY, CoreMin.Y, CoreMax.Y, DomainMin.Y, DomainMax.Y, Tile.SpacingCm);
	if (Request.FinerEdges != EVoxelLandDistantTileEdge::None)
	{
		for (const EVoxelLandDistantTileEdge Edge :
			{EVoxelLandDistantTileEdge::NegativeX, EVoxelLandDistantTileEdge::PositiveX,
				EVoxelLandDistantTileEdge::NegativeY, EVoxelLandDistantTileEdge::PositiveY})
		{
			if (EnumHasAnyFlags(Request.FinerEdges, Edge))
			{
				AddRim(Tile, Edge);
			}
		}
	}
	return {};
}

void FVoxelLandDistantTileBuild::FillAxis(TArray<int64>& Out, const int64 CoreMin, const int64 CoreMax,
	const int64 DomainMin, const int64 DomainMax, const int64 Spacing)
{
	constexpr int32 HaloAndEndpoints = 3;
	Out.Reserve(FVoxelLandDistantTileRequest::CellsPerAxis + HaloAndEndpoints);
	const int64 Preceding = FloorDivide(CoreMin - 1, Spacing) * Spacing;
	const int64 Following = (FloorDivide(CoreMax, Spacing) + 1) * Spacing;
	Out.Add(FMath::Max(DomainMin, Preceding));
	Out.Add(CoreMin);
	for (int64 Interior = (FloorDivide(CoreMin, Spacing) + 1) * Spacing; Interior < CoreMax; Interior += Spacing)
	{
		Out.Add(Interior);
	}
	Out.Add(CoreMax);
	Out.Add(FMath::Min(DomainMax, Following));
}

void FVoxelLandDistantTileBuild::AddRim(FVoxelLandDistantTileGeometry& Tile, const EVoxelLandDistantTileEdge Edge)
{
	const bool bXEdge = Edge == EVoxelLandDistantTileEdge::NegativeX || Edge == EVoxelLandDistantTileEdge::PositiveX;
	const bool bPositive = Edge == EVoxelLandDistantTileEdge::PositiveX || Edge == EVoxelLandDistantTileEdge::PositiveY;
	const TArray<int64>& Along = bXEdge ? Tile.AxisY : Tile.AxisX;
	const TArray<int64>& Across = bXEdge ? Tile.AxisX : Tile.AxisY;
	const int64 EdgeCoordinate = Across[bPositive ? Across.Num() - 2 : 1];
	const int64 FinerSpacing = Tile.SpacingCm / 2;
	for (int32 Cell = 0; Cell < Along.Num() - 3; ++Cell)
	{
		const int64 FinerSample = (FloorDivide(Along[Cell + 1], FinerSpacing) + 1) * FinerSpacing;
		if (FinerSample < Along[Cell + 2])
		{
			FVoxelLandDistantTileRimSample& Sample = Tile.Rim.AddDefaulted_GetRef();
			Sample.Edge = Edge;
			Sample.CellAlongEdge = Cell;
			Sample.PointCm =
				bXEdge ? FInt64Point(EdgeCoordinate, FinerSample) : FInt64Point(FinerSample, EdgeCoordinate);
		}
	}
}

void FVoxelLandDistantTileBuild::QueueSamples(
	const FVoxelLandDistantTileGeometry& Tile, TArray<FInt64Vector>& Locations) const
{
	const int32 NumSamples = Tile.AxisX.Num() * Tile.AxisY.Num() + Tile.Rim.Num();
	Locations.Reserve(NumSamples * (ProbesPerNormal + 1));
	for (const int64 Y : Tile.AxisY)
	{
		for (const int64 X : Tile.AxisX)
		{
			Locations.Emplace(X, Y, 0);
		}
	}
	for (const FVoxelLandDistantTileRimSample& Rim : Tile.Rim)
	{
		Locations.Emplace(Rim.PointCm.X, Rim.PointCm.Y, 0);
	}
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		const FInt64Vector Point = Locations[Index];
		AddNormalProbes(Point, Tile.Request.NormalStepCm, Locations);
	}
}

void FVoxelLandDistantTileBuild::AddNormalProbes(
	const FInt64Vector& Point, const int64 Step, TArray<FInt64Vector>& Locations) const
{
	Locations.Emplace(FMath::Max(Point.X - Step, DomainMin.X), Point.Y, 0);
	Locations.Emplace(FMath::Min(Point.X + Step, DomainMax.X), Point.Y, 0);
	Locations.Emplace(Point.X, FMath::Max(Point.Y - Step, DomainMin.Y), 0);
	Locations.Emplace(Point.X, FMath::Min(Point.Y + Step, DomainMax.Y), 0);
}

FVoxelLandError FVoxelLandDistantTileBuild::Sample(
	TConstArrayView<FInt64Vector> Locations, TArray<int32>& Heights, TFunctionRef<bool()> IsCancelled) const
{
	if (InfiniteGenerator)
	{
		return InfiniteGenerator->SampleHeightClipmap(Locations, Heights, IsCancelled);
	}
	check(FiniteGrid);
	Heights.Reserve(Locations.Num());
	for (int32 Index = 0; Index < Locations.Num(); ++Index)
	{
		if (Index % PollInterval == 0 && IsCancelled())
		{
			return Cancelled();
		}
		const FInt64Vector& Point = Locations[Index];
		int32 Height = 0;
		if (!FiniteGrid->Sample(Point.X, Point.Y, Height))
		{
			return {
				EVoxelLandErrorCode::InvalidMathDomain, TEXT("Completed finite grid rejected a distant tile sample.")};
		}
		Heights.Add(Height);
	}
	return {};
}

FVector3f FVoxelLandDistantTileBuild::ReadNormal(
	const int32 Probe, TConstArrayView<FInt64Vector> Locations, TConstArrayView<int32> Heights)
{
	const int64 DeltaX = Locations[Probe + 1].X - Locations[Probe].X;
	const int64 DeltaY = Locations[Probe + 3].Y - Locations[Probe + 2].Y;
	check(DeltaX > 0 && DeltaY > 0);
	const double Dx =
		(static_cast<int64>(Heights[Probe + 1]) - Heights[Probe]) / (DeltaX * FVoxelLandDistantHeightEncoding::Q8PerCm);
	const double Dy = (static_cast<int64>(Heights[Probe + 3]) - Heights[Probe + 2])
					/ (DeltaY * FVoxelLandDistantHeightEncoding::Q8PerCm);
	return FVector3f(-static_cast<float>(Dx), -static_cast<float>(Dy), 1.0f).GetSafeNormal();
}

FVoxelLandError FVoxelLandDistantTileBuild::StoreSamples(FVoxelLandDistantTileGeometry& Tile,
	TConstArrayView<FInt64Vector> Locations, TConstArrayView<int32> Heights, TFunctionRef<bool()> IsCancelled) const
{
	const int32 PageCount = Tile.AxisX.Num() * Tile.AxisY.Num();
	const int32 NumSamples = PageCount + Tile.Rim.Num();
	if (Heights.Num() != NumSamples * (ProbesPerNormal + 1))
	{
		return {EVoxelLandErrorCode::InvalidContext, TEXT("Distant terrain source returned a partial sample set.")};
	}

	Tile.HeightsQ8.Reserve(PageCount);
	Tile.EncodedHeights.Reserve(PageCount);
	Tile.Normals.Reserve(PageCount);
	Tile.MinHeightCm = TNumericLimits<double>::Max();
	Tile.MaxHeightCm = -TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		if (Index % PollInterval == 0 && IsCancelled())
		{
			return Cancelled();
		}
		const int32 HeightQ8 = Heights[Index];
		if (HeightQ8 < Encoding.MinQ8 || HeightQ8 > Encoding.MaxQ8)
		{
			return {EVoxelLandErrorCode::InvalidMathDomain,
				TEXT("Distant terrain height exceeds the shared encoding range.")};
		}
		const uint16 Encoded = Encoding.Encode(HeightQ8);
		const FVector3f Normal = ReadNormal(NumSamples + Index * ProbesPerNormal, Locations, Heights);
		const double RawCm = HeightQ8 / FVoxelLandDistantHeightEncoding::Q8PerCm;
		const double DecodedCm = Encoding.DecodeCm(Encoded);
		Tile.MinHeightCm = FMath::Min3(Tile.MinHeightCm, RawCm, DecodedCm);
		Tile.MaxHeightCm = FMath::Max3(Tile.MaxHeightCm, RawCm, DecodedCm);
		if (Index < PageCount)
		{
			Tile.HeightsQ8.Add(HeightQ8);
			Tile.EncodedHeights.Add(Encoded);
			Tile.Normals.Add(Normal);
		}
		else
		{
			FVoxelLandDistantTileRimSample& Rim = Tile.Rim[Index - PageCount];
			Rim.HeightQ8 = HeightQ8;
			Rim.EncodedHeight = Encoded;
			Rim.Normal = Normal;
		}
	}
	return {};
}

FVoxelLandError FVoxelLandDistantTileBuild::Cancelled()
{
	return {EVoxelLandErrorCode::Cancelled, TEXT("Distant terrain tile generation cancelled.")};
}
