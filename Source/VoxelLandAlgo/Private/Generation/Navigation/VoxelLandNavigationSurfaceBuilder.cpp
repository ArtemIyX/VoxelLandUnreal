#include "VoxelLandNavigationSurfaceBuilder.h"

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"

FVoxelLandNavigationSurfaceBuilder::FVoxelLandNavigationSurfaceBuilder(
	const FVoxelLandCollisionField& InField, const FVoxelLandNavigationTileLayout& InLayout)
	: Field(InField)
	, Layout(InLayout)
	, CellDimensions(Layout.SampleDimensions - FIntVector(1))
{
}

FVoxelLandNavigationTileResult FVoxelLandNavigationSurfaceBuilder::Build(
	FVoxelLandNavigationTileGeometry& Out, TFunctionRef<bool()> IsCancelled)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	const FVoxelLandNavigationTileResult Read = ReadSamples(IsCancelled);
	if (Read.Status != EStatus::Ready)
	{
		return Read;
	}
	if (!CollectCellVertices(IsCancelled))
	{
		return {EStatus::Cancelled, {}, {}};
	}
	return EmitFaces(Out, IsCancelled);
}

int32 FVoxelLandNavigationSurfaceBuilder::Flatten(const FIntVector& Point, const FIntVector& Dimensions)
{
	return Point.X + Dimensions.X * (Point.Y + Dimensions.Y * Point.Z);
}

FInt64Vector FVoxelLandNavigationSurfaceBuilder::GetSamplePosition(const FIntVector& Point) const
{
	return Layout.SampleBounds.Min + FInt64Vector(Point) * int64(Layout.SampleStride);
}

FVoxelLandNavigationTileResult FVoxelLandNavigationSurfaceBuilder::ReadSamples(TFunctionRef<bool()> IsCancelled)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	const FIntVector Size = Layout.SampleDimensions;
	Samples.SetNumUninitialized(Size.X * Size.Y * Size.Z);
	constexpr double DensityUnitsPerVoxel = 1024.0;
	int32 WriteIndex = 0;
	for (int32 Z = 0; Z < Size.Z; ++Z)
	{
		for (int32 Y = 0; Y < Size.Y; ++Y)
		{
			if (IsCancelled())
			{
				return {EStatus::Cancelled, {}, {}};
			}
			for (int32 X = 0; X < Size.X; ++X)
			{
				FInt64Vector OwnerCell = GetSamplePosition(FIntVector(X, Y, Z));
				FIntVector Corner = FIntVector::ZeroValue;
				if (Layout.AlignedDomain.IsSet())
				{
					for (int32 Axis = 0; Axis < 3; ++Axis)
					{
						if (OwnerCell[Axis] == Layout.AlignedDomain->Max[Axis])
						{
							// The zone's positive boundary uses its interior owner's stored halo.
							--OwnerCell[Axis];
							Corner[Axis] = 1;
						}
					}
				}
				double Density[2][2][2];
				FVoxelLandChunkKey Missing;
				const EVoxelLandCollisionFieldStatus Read = Field.ReadCell(OwnerCell, Density, &Missing);
				if (Read == EVoxelLandCollisionFieldStatus::Missing)
				{
					return {EStatus::Pending, {}, Missing};
				}
				if (Read != EVoxelLandCollisionFieldStatus::Available)
				{
					return {EStatus::Failed, TEXT("Invalid completed navigation density sample."), {}};
				}
				Samples[WriteIndex++] =
					static_cast<int16>(Density[Corner.Z][Corner.Y][Corner.X] * DensityUnitsPerVoxel);
			}
		}
	}
	return {EStatus::Ready, {}, {}};
}

FIntVector FVoxelLandNavigationSurfaceBuilder::GetCorner(int32 Index)
{
	return FIntVector(Index & 1, (Index >> 1) & 1, (Index >> 2) & 1);
}

bool FVoxelLandNavigationSurfaceBuilder::CollectCellVertices(TFunctionRef<bool()> IsCancelled)
{
	CellVertices.Init(INDEX_NONE, CellDimensions.X * CellDimensions.Y * CellDimensions.Z);
	for (int32 Z = 0; Z < CellDimensions.Z; ++Z)
	{
		for (int32 Y = 0; Y < CellDimensions.Y; ++Y)
		{
			if (IsCancelled())
			{
				return false;
			}
			for (int32 X = 0; X < CellDimensions.X; ++X)
			{
				const FIntVector Cell(X, Y, Z);
				int16 Corners[8];
				uint32 SolidMask = 0;
				for (int32 Corner = 0; Corner < UE_ARRAY_COUNT(Corners); ++Corner)
				{
					Corners[Corner] = Samples[Flatten(Cell + GetCorner(Corner), Layout.SampleDimensions)];
					SolidMask |= uint32(Corners[Corner] < 0) << Corner;
				}
				constexpr uint32 AllCorners = (1u << UE_ARRAY_COUNT(Corners)) - 1;
				if (SolidMask != 0 && SolidMask != AllCorners)
				{
					CellVertices[Flatten(Cell, CellDimensions)] = MixedVertices.Add(FindMixedCellVertex(Cell, Corners));
				}
			}
		}
	}
	return true;
}

FIntVector FVoxelLandNavigationSurfaceBuilder::FindMixedCellVertex(
	const FIntVector& Cell, const int16 (&Corners)[8]) const
{
	constexpr int32 Quantization = FVoxelLandNavigationTileLayout::QuantizationUnitsPerCell;
	const int32 StepQ = Layout.SampleStride * Quantization;
	FIntVector Sum = FIntVector::ZeroValue;
	int32 Crossings = 0;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		const int32 Bit = 1 << Axis;
		for (int32 A = 0; A < UE_ARRAY_COUNT(Corners); ++A)
		{
			if ((A & Bit) != 0)
			{
				continue;
			}
			const int32 B = A | Bit;
			if ((Corners[A] < 0) == (Corners[B] < 0))
			{
				continue;
			}
			const int32 Denominator = FMath::Abs(int32(Corners[B]) - int32(Corners[A]));
			const int32 AlongEdgeQ = (FMath::Abs(int32(Corners[A])) * StepQ + Denominator / 2) / Denominator;
			Sum += GetCorner(A) * StepQ;
			Sum[Axis] += AlongEdgeQ;
			++Crossings;
		}
	}
	check(Crossings > 0);
	const FInt64Vector Relative = GetSamplePosition(Cell) - Layout.OriginLattice;
	FIntVector Vertex;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		Vertex[Axis] = static_cast<int32>(Relative[Axis] * Quantization) + (Sum[Axis] + Crossings / 2) / Crossings;
	}
	return Vertex;
}

FVoxelLandNavigationTileResult FVoxelLandNavigationSurfaceBuilder::EmitFaces(
	FVoxelLandNavigationTileGeometry& Out, TFunctionRef<bool()> IsCancelled)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	VertexRemap.Init(INDEX_NONE, MixedVertices.Num());
	TArray<uint32> Border;
	const FInt64Vector First = (Layout.PaddedBounds.Min - Layout.SampleBounds.Min) / int64(Layout.SampleStride);
	for (int32 Z = static_cast<int32>(First.Z); Z < CellDimensions.Z; ++Z)
	{
		for (int32 Y = static_cast<int32>(First.Y); Y < CellDimensions.Y; ++Y)
		{
			if (IsCancelled())
			{
				return {EStatus::Cancelled, {}, {}};
			}
			for (int32 X = static_cast<int32>(First.X); X < CellDimensions.X; ++X)
			{
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					const EStatus Face = EmitFace(FIntVector(X, Y, Z), Axis, Out, Border);
					if (Face == EStatus::BudgetRefused)
					{
						return {Face, TEXT("Navigation tile exceeds the index budget."), {}};
					}
					if (Face != EStatus::Ready)
					{
						return {Face, TEXT("A navigation face is missing an incident surface vertex."), {}};
					}
				}
			}
		}
	}
	Out.CoreIndexCount = Out.Indices.Num();
	Out.Indices.Append(Border);
	return {Out.Indices.IsEmpty() ? EStatus::ReadyEmpty : EStatus::Ready, {}, {}};
}

EVoxelLandNavigationTileStatus FVoxelLandNavigationSurfaceBuilder::EmitFace(
	const FIntVector& Point, int32 Axis, FVoxelLandNavigationTileGeometry& Out, TArray<uint32>& Border)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	const int32 U = (Axis + 1) % 3;
	const int32 V = (Axis + 2) % 3;
	if (Point[U] == 0 || Point[V] == 0)
	{
		// An authorized boundary can cut off the two incident cells outside the zone.
		return EStatus::Ready;
	}
	FIntVector End = Point;
	++End[Axis];
	const bool bStartSolid = Samples[Flatten(Point, Layout.SampleDimensions)] < 0;
	if (bStartSolid == (Samples[Flatten(End, Layout.SampleDimensions)] < 0))
	{
		return EStatus::Ready;
	}
	constexpr int32 Offsets[4][2] = {{-1, -1}, {0, -1}, {0, 0}, {-1, 0}};
	int32 Ids[4];
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Offsets); ++Index)
	{
		FIntVector Cell = Point;
		Cell[U] += Offsets[Index][0];
		Cell[V] += Offsets[Index][1];
		Ids[Index] = CellVertices[Flatten(Cell, CellDimensions)];
		if (Ids[Index] == INDEX_NONE)
		{
			return EStatus::Failed;
		}
	}
	if (!bStartSolid)
	{
		Swap(Ids[1], Ids[3]);
	}
	const bool bCore = Layout.CoreBounds.ContainsOwner(GetSamplePosition(Point));
	if (!AppendTriangle(FIntVector(Ids[0], Ids[1], Ids[2]), bCore, Out, Border)
		|| !AppendTriangle(FIntVector(Ids[0], Ids[2], Ids[3]), bCore, Out, Border))
	{
		return EStatus::BudgetRefused;
	}
	return EStatus::Ready;
}

bool FVoxelLandNavigationSurfaceBuilder::HasArea(const FIntVector& A, const FIntVector& B, const FIntVector& C)
{
	const FInt64Vector U = FInt64Vector(B) - FInt64Vector(A);
	const FInt64Vector V = FInt64Vector(C) - FInt64Vector(A);
	return U.Y * V.Z != U.Z * V.Y || U.Z * V.X != U.X * V.Z || U.X * V.Y != U.Y * V.X;
}

bool FVoxelLandNavigationSurfaceBuilder::AppendTriangle(
	const FIntVector& Ids, bool bCore, FVoxelLandNavigationTileGeometry& Out, TArray<uint32>& Border)
{
	if (!HasArea(MixedVertices[Ids.X], MixedVertices[Ids.Y], MixedVertices[Ids.Z]))
	{
		return true;
	}
	constexpr int32 IndicesPerTriangle = 3;
	if (Out.Indices.Num() + Border.Num() > FVoxelLandNavigationTileExtractor::MaxOutputIndices - IndicesPerTriangle)
	{
		return false;
	}
	TArray<uint32>& Target = bCore ? Out.Indices : Border;
	Target.Add(MapVertex(Ids.X, Out));
	Target.Add(MapVertex(Ids.Y, Out));
	Target.Add(MapVertex(Ids.Z, Out));
	return true;
}

uint32 FVoxelLandNavigationSurfaceBuilder::MapVertex(int32 Index, FVoxelLandNavigationTileGeometry& Out)
{
	int32& Compact = VertexRemap[Index];
	if (Compact == INDEX_NONE)
	{
		Compact = Out.VerticesQ.Add(MixedVertices[Index]);
	}
	return static_cast<uint32>(Compact);
}
