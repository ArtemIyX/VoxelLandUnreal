#include "Generation/DistantTerrain/VoxelLandDistantCoverageRaster.h"

#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoverageRasterFrame.h"
#include "Data/Meshing/VoxelLandMeshData.h"
#include "Generation/DistantTerrain/VoxelLandDistantCoverage.h"
#include "VoxelLandDistantCoverageEdge.h"

class FVoxelLandCoverageProjection final
{
public:
	static constexpr uint8 CenterCovered = 1 << 0;
	static constexpr uint8 ContainsBoundary = 1 << 1;
	static constexpr int32 MaxTriangles = 32768;
	static constexpr int32 MaxCellVisits = 4 * 1024 * 1024;
	static constexpr double MaxLogicalCm = double(int64{1} << 50);
	static constexpr double CellInset = 1.e-9;

	static bool IsValid(const FVoxelLandDistantCoverageRasterFrame& Frame, const FVector2D& MeshLogicalOriginCm,
		const FVoxelLandMeshData& Mesh, TConstArrayView<uint8> Cells);
	static bool AccumulateMesh(const FVoxelLandDistantCoverageRasterFrame& Frame, const FVector2D& MeshLogicalOriginCm,
		const FVoxelLandMeshData& Mesh, TArrayView<uint8> Cells);

private:
	static constexpr uint8 FirstSide = 1 << 0;
	static constexpr uint8 SecondSide = 1 << 1;
	static constexpr uint8 Interior = FirstSide | SecondSide;
	static bool IsBoundedPoint(const FVector2D& Value);
	static FIntRect CellBounds(const FVector2D& Min, const FVector2D& Max, FIntPoint Size);
	static bool ReserveVisits(const FIntRect& Bounds, int32& Remaining);
	static void AddEdge(TMap<FVoxelLandDistantCoverageEdge, uint8>& Edges, const FVector2D& A, const FVector2D& B,
		const FVector2D& InteriorPoint);
	static bool ClipAxis(double Origin, double Direction, double Lower, double Upper, double& Enter, double& Leave);
	static bool CrossesCell(const FVoxelLandDistantCoverageEdge& Edge, int32 X, int32 Y);
	static void RasterCenters(const FVector2D (&Triangle)[3], double InverseArea, const FIntRect& Bounds, int32 Stride,
		TArrayView<uint8> Cells);
};

bool FVoxelLandCoverageProjection::IsBoundedPoint(const FVector2D& Value)
{
	return FMath::Abs(Value.X) <= MaxLogicalCm && FMath::Abs(Value.Y) <= MaxLogicalCm;
}

bool FVoxelLandCoverageProjection::IsValid(const FVoxelLandDistantCoverageRasterFrame& Frame,
	const FVector2D& MeshLogicalOriginCm, const FVoxelLandMeshData& Mesh, const TConstArrayView<uint8> Cells)
{
	if (Frame.Size.X < 1 || Frame.Size.X > FVoxelLandDistantCoverage::MaxAxis || Frame.Size.Y < 1
		|| Frame.Size.Y > FVoxelLandDistantCoverage::MaxAxis || Frame.CellSizeCm < 1
		|| Cells.Num() != Frame.Size.X * Frame.Size.Y || !IsBoundedPoint(Frame.LogicalOriginCm)
		|| !IsBoundedPoint(MeshLogicalOriginCm) || Mesh.Indices.Num() % 3 != 0 || Mesh.Indices.Num() / 3 > MaxTriangles)
	{
		return false;
	}

	for (const uint32 Index : Mesh.Indices)
	{
		if (Index >= static_cast<uint32>(Mesh.Vertices.Num()))
		{
			return false;
		}
		const FVector3f& Position = Mesh.Vertices[Index].Position;
		if (!IsBoundedPoint(FVector2D(Position.X, Position.Y)))
		{
			return false;
		}
	}
	return true;
}

FIntRect FVoxelLandCoverageProjection::CellBounds(const FVector2D& Min, const FVector2D& Max, const FIntPoint Size)
{
	return FIntRect(FMath::FloorToInt(FMath::Clamp(Min.X, 0.0, double(Size.X))),
		FMath::FloorToInt(FMath::Clamp(Min.Y, 0.0, double(Size.Y))),
		FMath::CeilToInt(FMath::Clamp(Max.X, 0.0, double(Size.X))),
		FMath::CeilToInt(FMath::Clamp(Max.Y, 0.0, double(Size.Y))));
}

bool FVoxelLandCoverageProjection::ReserveVisits(const FIntRect& Bounds, int32& Remaining)
{
	const int32 Visits = Bounds.Width() * Bounds.Height();
	if (Visits > Remaining)
	{
		return false;
	}
	Remaining -= Visits;
	return true;
}

void FVoxelLandCoverageProjection::AddEdge(TMap<FVoxelLandDistantCoverageEdge, uint8>& Edges, const FVector2D& A,
	const FVector2D& B, const FVector2D& InteriorPoint)
{
	const bool bAscending = A.X < B.X || (A.X == B.X && A.Y <= B.Y);
	const FVoxelLandDistantCoverageEdge Edge{bAscending ? A : B, bAscending ? B : A};
	const double Side = FVector2D::CrossProduct(Edge.Last - Edge.First, InteriorPoint - Edge.First);
	Edges.FindOrAdd(Edge) |= Side > 0.0 ? FirstSide : SecondSide;
}

bool FVoxelLandCoverageProjection::ClipAxis(
	const double Origin, const double Direction, const double Lower, const double Upper, double& Enter, double& Leave)
{
	if (Direction == 0.0)
	{
		return Origin > Lower && Origin < Upper;
	}
	const double First = (Lower - Origin) / Direction;
	const double Last = (Upper - Origin) / Direction;
	Enter = FMath::Max(Enter, FMath::Min(First, Last));
	Leave = FMath::Min(Leave, FMath::Max(First, Last));
	return Enter < Leave;
}

bool FVoxelLandCoverageProjection::CrossesCell(const FVoxelLandDistantCoverageEdge& Edge, const int32 X, const int32 Y)
{
	const FVector2D Direction = Edge.Last - Edge.First;
	double Enter = 0.0;
	double Leave = 1.0;
	return ClipAxis(Edge.First.X, Direction.X, X + CellInset, X + 1.0 - CellInset, Enter, Leave)
		&& ClipAxis(Edge.First.Y, Direction.Y, Y + CellInset, Y + 1.0 - CellInset, Enter, Leave);
}

void FVoxelLandCoverageProjection::RasterCenters(const FVector2D (&Triangle)[3], const double InverseArea,
	const FIntRect& Bounds, const int32 Stride, const TArrayView<uint8> Cells)
{
	const FVector2D AB = Triangle[1] - Triangle[0];
	const FVector2D AC = Triangle[2] - Triangle[0];
	for (int32 Y = Bounds.Min.Y; Y < Bounds.Max.Y; ++Y)
	{
		for (int32 X = Bounds.Min.X; X < Bounds.Max.X; ++X)
		{
			const FVector2D AP(X + 0.5 - Triangle[0].X, Y + 0.5 - Triangle[0].Y);
			const double AlongB = FVector2D::CrossProduct(AP, AC) * InverseArea;
			const double AlongC = FVector2D::CrossProduct(AB, AP) * InverseArea;
			if (AlongB >= 0.0 && AlongC >= 0.0 && AlongB + AlongC <= 1.0)
			{
				Cells[X + Y * Stride] |= CenterCovered;
			}
		}
	}
}

bool FVoxelLandCoverageProjection::AccumulateMesh(const FVoxelLandDistantCoverageRasterFrame& Frame,
	const FVector2D& MeshLogicalOriginCm, const FVoxelLandMeshData& Mesh, const TArrayView<uint8> Cells)
{
	TMap<FVoxelLandDistantCoverageEdge, uint8> Edges;
	Edges.Reserve(Mesh.Indices.Num());
	const FVector2D LocalOrigin = MeshLogicalOriginCm - Frame.LogicalOriginCm;
	const double InverseSize = 1.0 / Frame.CellSizeCm;
	int32 Remaining = MaxCellVisits;
	for (int32 Index = 0; Index < Mesh.Indices.Num(); Index += 3)
	{
		FVector2D Triangle[3];
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const FVector3f& Position = Mesh.Vertices[Mesh.Indices[Index + Corner]].Position;
			Triangle[Corner] = (LocalOrigin + FVector2D(Position.X, Position.Y)) * InverseSize;
		}

		const double Area = FVector2D::CrossProduct(Triangle[1] - Triangle[0], Triangle[2] - Triangle[0]);
		if (Area == 0.0)
		{
			continue;
		}

		const FVector2D Min(FMath::Min3(Triangle[0].X, Triangle[1].X, Triangle[2].X),
			FMath::Min3(Triangle[0].Y, Triangle[1].Y, Triangle[2].Y));
		const FVector2D Max(FMath::Max3(Triangle[0].X, Triangle[1].X, Triangle[2].X),
			FMath::Max3(Triangle[0].Y, Triangle[1].Y, Triangle[2].Y));
		const FIntRect Bounds = CellBounds(Min, Max, Frame.Size);
		if (!ReserveVisits(Bounds, Remaining))
		{
			return false;
		}
		RasterCenters(Triangle, 1.0 / Area, Bounds, Frame.Size.X, Cells);
		AddEdge(Edges, Triangle[0], Triangle[1], Triangle[2]);
		AddEdge(Edges, Triangle[1], Triangle[2], Triangle[0]);
		AddEdge(Edges, Triangle[2], Triangle[0], Triangle[1]);
	}

	// The boundary of a triangle union lies on edges that lack support on one side.
	// Keep the far draw anywhere such an edge passes through the interior of a cell.
	for (const TPair<FVoxelLandDistantCoverageEdge, uint8>& Item : Edges)
	{
		if (Item.Value == Interior)
		{
			continue;
		}
		const FVoxelLandDistantCoverageEdge& Edge = Item.Key;
		const FVector2D Min(FMath::Min(Edge.First.X, Edge.Last.X), FMath::Min(Edge.First.Y, Edge.Last.Y));
		const FVector2D Max(FMath::Max(Edge.First.X, Edge.Last.X), FMath::Max(Edge.First.Y, Edge.Last.Y));
		const FIntRect Bounds = CellBounds(Min, Max, Frame.Size);
		if (!ReserveVisits(Bounds, Remaining))
		{
			return false;
		}
		for (int32 Y = Bounds.Min.Y; Y < Bounds.Max.Y; ++Y)
		{
			for (int32 X = Bounds.Min.X; X < Bounds.Max.X; ++X)
			{
				if (CrossesCell(Edge, X, Y))
				{
					Cells[X + Y * Frame.Size.X] |= ContainsBoundary;
				}
			}
		}
	}
	return true;
}

bool FVoxelLandDistantCoverageRaster::Accumulate(const FVoxelLandDistantCoverageRasterFrame& Frame,
	const FVector2D& MeshLogicalOriginCm, const FVoxelLandMeshData& Mesh, const TArrayView<uint8> Cells)
{
	if (!FVoxelLandCoverageProjection::IsValid(Frame, MeshLogicalOriginCm, Mesh, Cells))
	{
		return false;
	}

	TArray<uint8> Staged(Cells.GetData(), Cells.Num());
	if (!FVoxelLandCoverageProjection::AccumulateMesh(Frame, MeshLogicalOriginCm, Mesh, Staged))
	{
		return false;
	}

	FMemory::Memcpy(Cells.GetData(), Staged.GetData(), Cells.Num());
	return true;
}

void FVoxelLandDistantCoverageRaster::Resolve(const TArrayView<uint8> Cells)
{
	for (uint8& Coverage : Cells)
	{
		Coverage = Coverage == FVoxelLandCoverageProjection::CenterCovered ? 1 : 0;
	}
}
