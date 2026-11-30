#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"

#include "Data/Field/Chunks/VoxelLandChunkData.h"
#include "Data/Navigation/VoxelLandNavigationTileLayout.h"
#include "Generation/Collision/VoxelLandCollisionField.h"

class FVoxelLandNavigationLayoutRules final
{
public:
	static constexpr int64 MaxLatticeCoordinate = int64(1) << 34;
	static constexpr double MaxLogicalCm = double(int64(1) << 45);
	static constexpr int32 MaxSampleAxis = 513;

	static bool IsCoordinateSupported(int64 Value)
	{
		return Value >= -MaxLatticeCoordinate && Value <= MaxLatticeCoordinate;
	}

	static bool AreBoundsSupported(const FVoxelLandNavigationLatticeBounds& Bounds, double VoxelSizeCm)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (Bounds.Min[Axis] > Bounds.Max[Axis] || !IsCoordinateSupported(Bounds.Min[Axis])
				|| !IsCoordinateSupported(Bounds.Max[Axis])
				|| FMath::Abs(double(Bounds.Min[Axis]) * VoxelSizeCm) > MaxLogicalCm
				|| FMath::Abs(double(Bounds.Max[Axis]) * VoxelSizeCm) > MaxLogicalCm)
			{
				return false;
			}
		}
		return true;
	}

	static int64 AlignDown(int64 Value, int32 Stride)
	{
		const int64 Remainder = Value % Stride;
		return Value - Remainder - (Remainder < 0 ? Stride : 0);
	}

	static FVoxelLandNavigationLatticeBounds Intersect(
		const FVoxelLandNavigationLatticeBounds& A, const FVoxelLandNavigationLatticeBounds& B)
	{
		return {FInt64Vector(FMath::Max(A.Min.X, B.Min.X), FMath::Max(A.Min.Y, B.Min.Y), FMath::Max(A.Min.Z, B.Min.Z)),
			FInt64Vector(FMath::Min(A.Max.X, B.Max.X), FMath::Min(A.Max.Y, B.Max.Y), FMath::Min(A.Max.Z, B.Max.Z))};
	}

	static bool HasExtent(const FVoxelLandNavigationLatticeBounds& Bounds)
	{
		return Bounds.Min.X < Bounds.Max.X && Bounds.Min.Y < Bounds.Max.Y && Bounds.Min.Z < Bounds.Max.Z;
	}

	static bool ResolveCounts(FVoxelLandNavigationTileLayout& Layout)
	{
		int64 Total = 1;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int64 Count =
				(Layout.SampleBounds.Max[Axis] - Layout.SampleBounds.Min[Axis]) / Layout.SampleStride + 1;
			if (Count < 2 || Count > MaxSampleAxis
				|| Total > FVoxelLandNavigationTileExtractor::MaxLatticeSamples / Count)
			{
				return false;
			}
			Total *= Count;
			Layout.SampleDimensions[Axis] = static_cast<int32>(Count);
		}
		return true;
	}

	static int64 CountChunkBox(const FIntVector& First, const FIntVector& Last)
	{
		const FInt64Vector Span = FInt64Vector(Last) - FInt64Vector(First) + FInt64Vector(1);
		return Span.X * Span.Y * Span.Z;
	}
};

FVoxelLandNavigationTileResult FVoxelLandNavigationTileExtractor::Resolve(
	const FVoxelLandNavigationTileRequest& Request, double BaseVoxelSizeCm, FVoxelLandNavigationTileLayout& OutLayout)
{
	using FRule = FVoxelLandNavigationLayoutRules;
	using EStatus = EVoxelLandNavigationTileStatus;
	if (Request.SampleLOD > 1)
	{
		return {EStatus::UnsupportedResolution, TEXT("Navigation tiles support sample LOD 0 and 1."), {}};
	}
	if (Request.TileSizeCells > MaxTileSizeCells || Request.BorderCells > MaxBorderCells)
	{
		return {EStatus::BudgetRefused, TEXT("Navigation tile dimensions exceed the extraction limit."), {}};
	}
	const int32 Stride = 1 << Request.SampleLOD;
	if (!FMath::IsFinite(BaseVoxelSizeCm) || BaseVoxelSizeCm <= 0.0 || Request.GridRevision == 0
		|| Request.TileSizeCells <= 0 || Request.BorderCells < 0 || Request.MinZ >= Request.MaxZ
		|| !FRule::IsCoordinateSupported(Request.GridOrigin.X) || !FRule::IsCoordinateSupported(Request.GridOrigin.Y)
		|| !FRule::IsCoordinateSupported(Request.MinZ) || !FRule::IsCoordinateSupported(Request.MaxZ))
	{
		return {EStatus::Failed, TEXT("Invalid navigation tile grid, vertical window, or field scale."), {}};
	}
	if (Request.GridOrigin.X % Stride || Request.GridOrigin.Y % Stride || Request.TileSizeCells % Stride
		|| Request.BorderCells % Stride || Request.MinZ % Stride || Request.MaxZ % Stride)
	{
		return {EStatus::Failed, TEXT("Navigation tile dimensions must align to the selected sample lattice."), {}};
	}

	FVoxelLandNavigationTileLayout Layout;
	Layout.Request = Request;
	Layout.SampleStride = Stride;
	Layout.BaseVoxelSizeCm = BaseVoxelSizeCm;
	Layout.OriginLattice = FInt64Vector(Request.GridOrigin.X + int64(Request.Tile.X) * Request.TileSizeCells,
		Request.GridOrigin.Y + int64(Request.Tile.Y) * Request.TileSizeCells, Request.MinZ);
	Layout.NominalCoreBounds = {
		Layout.OriginLattice, FInt64Vector(Layout.OriginLattice.X + Request.TileSizeCells,
								  Layout.OriginLattice.Y + Request.TileSizeCells, Request.MaxZ)};
	Layout.CoreBounds = Layout.NominalCoreBounds;
	const FInt64Vector Border(Request.BorderCells, Request.BorderCells, 0);
	Layout.PaddedBounds = {Layout.CoreBounds.Min - Border, Layout.CoreBounds.Max + Border};
	if (!FRule::AreBoundsSupported(Layout.PaddedBounds, BaseVoxelSizeCm))
	{
		return {EStatus::Failed, TEXT("Navigation tile exceeds the supported logical coordinate range."), {}};
	}

	if (Request.Domain.IsSet())
	{
		FVoxelLandNavigationLatticeBounds Domain = Request.Domain.GetValue();
		if (!FRule::AreBoundsSupported(Domain, BaseVoxelSizeCm) || !FRule::HasExtent(Domain))
		{
			return {EStatus::Failed, TEXT("Invalid navigation zone boundary."), {}};
		}
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int64 Down = FRule::AlignDown(Domain.Min[Axis], Stride);
			Domain.Min[Axis] = Down < Domain.Min[Axis] ? Down + Stride : Down;
			Domain.Max[Axis] = FRule::AlignDown(Domain.Max[Axis], Stride);
		}
		Layout.CoreBounds = FRule::Intersect(Layout.CoreBounds, Domain);
		if (!FRule::HasExtent(Layout.CoreBounds))
		{
			return {EStatus::OutsideDomain, {}, {}};
		}
		Layout.PaddedBounds = FRule::Intersect(Layout.PaddedBounds, Domain);
		Layout.AlignedDomain = Domain;
	}
	Layout.SampleBounds = {Layout.PaddedBounds.Min - FInt64Vector(Stride), Layout.PaddedBounds.Max};
	if (Layout.AlignedDomain.IsSet())
	{
		Layout.SampleBounds = FRule::Intersect(Layout.SampleBounds, Layout.AlignedDomain.GetValue());
	}
	if (!FRule::AreBoundsSupported(Layout.SampleBounds, BaseVoxelSizeCm))
	{
		return {EStatus::Failed, TEXT("Navigation seam support exceeds the logical coordinate range."), {}};
	}
	if (!FRule::ResolveCounts(Layout))
	{
		return {EStatus::BudgetRefused, TEXT("Navigation tile exceeds the sample budget."), {}};
	}

	Layout.RequiredCellBounds = Layout.SampleBounds;
	if (Layout.AlignedDomain.IsSet())
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (Layout.SampleBounds.Max[Axis] == Layout.AlignedDomain->Max[Axis])
			{
				--Layout.RequiredCellBounds.Max[Axis];
			}
		}
	}
	FVoxelLandChunkKey First;
	FVoxelLandChunkKey Last;
	if (!FVoxelLandCollisionField::TryGetCellOwner(Layout.RequiredCellBounds.Min, First)
		|| !FVoxelLandCollisionField::TryGetCellOwner(Layout.RequiredCellBounds.Max, Last))
	{
		return {EStatus::Failed, TEXT("Invalid navigation field owner coordinates."), {}};
	}
	if (FRule::CountChunkBox(First.Coordinate, Last.Coordinate) > MaxSourceChunks)
	{
		return {EStatus::BudgetRefused, TEXT("Navigation tile exceeds the source chunk budget."), {}};
	}
	Layout.ContentKey = HashLayout(Layout);
	OutLayout = MoveTemp(Layout);
	return {EStatus::Ready, {}, {}};
}

FVoxelLandNavigationTileResult FVoxelLandNavigationTileExtractor::ValidateLayout(const FVoxelLandCollisionField& Field,
	const FVoxelLandNavigationTileLayout& Layout, FVoxelLandNavigationTileLayout& Out)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	if (!Field.IsValid() || Field.GetVoxelSizeCm() != Layout.BaseVoxelSizeCm)
	{
		return {EStatus::Failed, TEXT("Navigation layout and completed field use different base lattices."), {}};
	}
	const FVoxelLandNavigationTileResult Resolved = Resolve(Layout.Request, Field.GetVoxelSizeCm(), Out);
	if (Resolved.Status != EStatus::Ready)
	{
		return Resolved;
	}
	if (Layout.ContentKey != Out.ContentKey)
	{
		return {EStatus::Failed, TEXT("Navigation layout identity no longer matches its request."), {}};
	}
	return Resolved;
}

FVoxelLandNavigationTileResult FVoxelLandNavigationTileExtractor::CollectSourceKeys(
	const FVoxelLandCollisionField& Field, const FVoxelLandNavigationTileLayout& Layout,
	TArray<FVoxelLandChunkKey>& Out)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	FVoxelLandNavigationTileLayout Checked;
	const FVoxelLandNavigationTileResult Validation = ValidateLayout(Field, Layout, Checked);
	if (Validation.Status != EStatus::Ready)
	{
		return Validation;
	}
	return CollectResolvedSourceKeys(Field, Checked, Out);
}

FVoxelLandNavigationTileResult FVoxelLandNavigationTileExtractor::CollectResolvedSourceKeys(
	const FVoxelLandCollisionField& Field, const FVoxelLandNavigationTileLayout& Layout,
	TArray<FVoxelLandChunkKey>& Out)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	const FVoxelLandNavigationLatticeBounds& Bounds = Layout.RequiredCellBounds;
	FVoxelLandChunkKey First;
	FVoxelLandChunkKey Last;
	if (!FVoxelLandCollisionField::TryGetCellOwner(Bounds.Min, First)
		|| !FVoxelLandCollisionField::TryGetCellOwner(Bounds.Max, Last))
	{
		return {EStatus::Failed, TEXT("Could not locate navigation source chunks."), {}};
	}
	TArray<FVoxelLandChunkKey> Keys;
	Keys.Reserve(static_cast<int32>(FVoxelLandNavigationLayoutRules::CountChunkBox(First.Coordinate, Last.Coordinate)));
	TSet<FVoxelLandChunkKey> Seen;
	constexpr int64 Width = FVoxelLandChunkData::Cells;
	for (int64 Z = First.Coordinate.Z; Z <= Last.Coordinate.Z; ++Z)
	{
		for (int64 Y = First.Coordinate.Y; Y <= Last.Coordinate.Y; ++Y)
		{
			for (int64 X = First.Coordinate.X; X <= Last.Coordinate.X; ++X)
			{
				const FInt64Vector Cell(FMath::Max(X * Width, Bounds.Min.X), FMath::Max(Y * Width, Bounds.Min.Y),
					FMath::Max(Z * Width, Bounds.Min.Z));
				TOptional<FVoxelLandChunkKey> Owner;
				if (!Field.TryGetCellDependency(Cell, Owner))
				{
					return {EStatus::Failed, TEXT("Could not resolve a navigation source chunk."), {}};
				}
				if (Owner.IsSet() && !Seen.Contains(Owner.GetValue()))
				{
					Seen.Add(Owner.GetValue());
					Keys.Add(Owner.GetValue());
				}
			}
		}
	}
	if (Keys.IsEmpty())
	{
		return {EStatus::OutsideDomain, {}, {}};
	}
	Out = MoveTemp(Keys);
	return {EStatus::Ready, {}, {}};
}
