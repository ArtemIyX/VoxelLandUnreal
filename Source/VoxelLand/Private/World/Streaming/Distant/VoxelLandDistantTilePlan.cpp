#include "VoxelLandDistantTilePlan.h"

#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "Math/IntRect.h"

class FVoxelLandDistantPlanInternals final
{
public:
	using FBounds = FInt64Rect;

	static int64 FloorToGrid(const int64 Coordinate, const int64 Span)
	{
		const int64 Remainder = Coordinate % Span;
		return Coordinate - Remainder - (Remainder < 0 ? Span : 0);
	}

	static int64 TileSpan(const int32 Lod)
	{
		return int64{FVoxelLandDistantTileRequest::CellsPerAxis} * FVoxelLandDistantPlanSettings::BaseSpacingCm << Lod;
	}

	static FBounds AlignOutward(const FInt64Point& Center, const int64 Radius, const int64 Span)
	{
		return {{FloorToGrid(Center.X - Radius, Span), FloorToGrid(Center.Y - Radius, Span)},
			{-FloorToGrid(-Center.X - Radius, Span), -FloorToGrid(-Center.Y - Radius, Span)}};
	}

	static bool Overlaps(const FBounds& A, const FBounds& B)
	{
		return A.Min.X < B.Max.X && A.Max.X > B.Min.X && A.Min.Y < B.Max.Y && A.Max.Y > B.Min.Y;
	}

	static EVoxelLandDistantTileEdge GetFinerEdges(const FBounds& Tile, const FBounds& Inner)
	{
		EVoxelLandDistantTileEdge Edges = EVoxelLandDistantTileEdge::None;
		if (Tile.Min.Y < Inner.Max.Y && Tile.Max.Y > Inner.Min.Y)
		{
			if (Tile.Min.X == Inner.Max.X)
			{
				Edges |= EVoxelLandDistantTileEdge::NegativeX;
			}
			if (Tile.Max.X == Inner.Min.X)
			{
				Edges |= EVoxelLandDistantTileEdge::PositiveX;
			}
		}
		if (Tile.Min.X < Inner.Max.X && Tile.Max.X > Inner.Min.X)
		{
			if (Tile.Min.Y == Inner.Max.Y)
			{
				Edges |= EVoxelLandDistantTileEdge::NegativeY;
			}
			if (Tile.Max.Y == Inner.Min.Y)
			{
				Edges |= EVoxelLandDistantTileEdge::PositiveY;
			}
		}
		return Edges;
	}

	static bool AddRing(const FBounds& Outer, const FBounds& Inner, const FBounds& Domain,
		const FVoxelLandDistantTileRequest& Prototype, TArray<FVoxelLandDistantTileRequest>& Requests)
	{
		const int64 Span = TileSpan(Prototype.Key.Lod);
		const int64 Columns = (Outer.Max.X - Outer.Min.X) / Span;
		const int64 Rows = (Outer.Max.Y - Outer.Min.Y) / Span;
		if (Columns <= 0 || Rows <= 0 || Columns * Rows > FVoxelLandDistantPlanSettings::MaxVisitedTiles)
		{
			return false;
		}
		for (int64 Y = Outer.Min.Y; Y < Outer.Max.Y; Y += Span)
		{
			for (int64 X = Outer.Min.X; X < Outer.Max.X; X += Span)
			{
				const FBounds Tile{{X, Y}, {X + Span, Y + Span}};
				if ((Prototype.Key.Lod != 0 && Overlaps(Tile, Inner)) || !Overlaps(Tile, Domain))
				{
					continue;
				}
				if (Requests.Num() == FVoxelLandDistantPlanSettings::MaxTiles)
				{
					return false;
				}
				FVoxelLandDistantTileRequest& Request = Requests.Add_GetRef(Prototype);
				Request.Key.Coordinate = {X / Span, Y / Span};
				if (Prototype.Key.Lod != 0)
				{
					Request.FinerEdges = GetFinerEdges(Tile, Inner);
				}
			}
		}
		return true;
	}

	static int64 DistanceToHandoff(const FVoxelLandDistantTileKey& Key, const FInt64Point& Center, int64 NearRadius)
	{
		const int64 Span = TileSpan(Key.Lod);
		const int64 Dx = FMath::Abs(Key.Coordinate.X * Span + Span / 2 - Center.X);
		const int64 Dy = FMath::Abs(Key.Coordinate.Y * Span + Span / 2 - Center.Y);
		return FMath::Abs(FMath::Max(Dx, Dy) - NearRadius);
	}

	static bool IsHigherPriority(const FVoxelLandDistantTileRequest& A, const FVoxelLandDistantTileRequest& B,
		const FInt64Point& Center, int64 NearRadius)
	{
		const int64 DistA = DistanceToHandoff(A.Key, Center, NearRadius);
		const int64 DistB = DistanceToHandoff(B.Key, Center, NearRadius);
		if (DistA != DistB)
		{
			return DistA < DistB;
		}
		if (A.Key.Lod != B.Key.Lod)
		{
			return A.Key.Lod < B.Key.Lod;
		}
		const FInt64Point KeyA = A.Key.Coordinate;
		const FInt64Point KeyB = B.Key.Coordinate;
		return KeyA.Y != KeyB.Y ? KeyA.Y < KeyB.Y : KeyA.X < KeyB.X;
	}
};

bool FVoxelLandDistantTilePlan::TrySnap(const FVector& LogicalView, FInt64Point& OutAnchorCm)
{
	using FMaths = FVoxelLandDistantPlanInternals;
	constexpr int64 Limit = FVoxelLandDistantTileRequest::MaxLogicalCoordinateCm / 2;
	if (!FMath::IsFinite(LogicalView.X) || !FMath::IsFinite(LogicalView.Y) || FMath::Abs(LogicalView.X) > double(Limit)
		|| FMath::Abs(LogicalView.Y) > double(Limit))
	{
		return false;
	}
	const int64 Span = FMaths::TileSpan(0);
	OutAnchorCm = {FMaths::FloorToGrid(FMath::FloorToInt64(LogicalView.X), Span) + Span / 2,
		FMaths::FloorToGrid(FMath::FloorToInt64(LogicalView.Y), Span) + Span / 2};
	return true;
}

bool FVoxelLandDistantTilePlan::Build(const FInt64Point& AnchorCm, const FVoxelLandDistantPlanSettings& Settings,
	const FVoxelLandM4HeightGrid* FiniteGrid, TArray<FVoxelLandDistantTileRequest>& Out)
{
	using FMaths = FVoxelLandDistantPlanInternals;
	constexpr int64 Limit = FVoxelLandDistantTileRequest::MaxLogicalCoordinateCm;
	if (AnchorCm.X < -Limit / 2 || AnchorCm.X > Limit / 2 || AnchorCm.Y < -Limit / 2 || AnchorCm.Y > Limit / 2
		|| Settings.RingCount < 3 || Settings.RingCount > 4 || Settings.NearRadiusCm < 1
		|| Settings.FarRadiusCm <= Settings.NearRadiusCm || Settings.FarRadiusCm > Settings.MaxRadiusCm
		|| Settings.NormalStepCm < 1)
	{
		return false;
	}

	FMaths::FBounds Domain{{-Limit, -Limit}, {Limit, Limit}};
	if (FiniteGrid)
	{
		FiniteGrid->GetBoundsCm(Domain.Min.X, Domain.Min.Y, Domain.Max.X, Domain.Max.Y);
	}
	TArray<FVoxelLandDistantTileRequest> Requests;
	Requests.Reserve(FVoxelLandDistantPlanSettings::MaxTiles);
	FMaths::FBounds Inner{AnchorCm, AnchorCm};
	FVoxelLandDistantTileRequest Prototype;
	Prototype.BaseSpacingCm = FVoxelLandDistantPlanSettings::BaseSpacingCm;
	Prototype.NormalStepCm = Settings.NormalStepCm;
	Prototype.SourceRevision = Settings.SourceRevision;
	for (uint8 Lod = 0; Lod < Settings.RingCount; ++Lod)
	{
		const int64 Alignment = FMaths::TileSpan(FMath::Min<int32>(Lod + 1, Settings.RingCount - 1));
		const int64 Radius =
			Settings.NearRadiusCm + (Settings.FarRadiusCm - Settings.NearRadiusCm) * (Lod + 1) / Settings.RingCount;
		FMaths::FBounds Outer = FMaths::AlignOutward(AnchorCm, Radius, Alignment);
		if (Lod != 0)
		{
			// A skipped ring would put two non-adjacent sample spacings on one edge.
			const int64 Span = FMaths::TileSpan(Lod);
			Outer.Min.X = FMath::Min(Outer.Min.X, FMaths::FloorToGrid(Inner.Min.X - Span, Alignment));
			Outer.Min.Y = FMath::Min(Outer.Min.Y, FMaths::FloorToGrid(Inner.Min.Y - Span, Alignment));
			Outer.Max.X = FMath::Max(Outer.Max.X, -FMaths::FloorToGrid(-Inner.Max.X - Span, Alignment));
			Outer.Max.Y = FMath::Max(Outer.Max.Y, -FMaths::FloorToGrid(-Inner.Max.Y - Span, Alignment));
		}
		Prototype.Key.Lod = Lod;
		if (!FMaths::AddRing(Outer, Inner, Domain, Prototype, Requests))
		{
			return false;
		}
		Inner = Outer;
	}

	Requests.Sort([&AnchorCm, &Settings](const FVoxelLandDistantTileRequest& A, const FVoxelLandDistantTileRequest& B) {
		return FMaths::IsHigherPriority(A, B, AnchorCm, Settings.NearRadiusCm);
	});
	Out = MoveTemp(Requests);
	return true;
}
