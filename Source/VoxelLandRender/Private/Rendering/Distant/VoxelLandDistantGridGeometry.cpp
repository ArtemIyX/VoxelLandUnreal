#include "VoxelLandDistantGridGeometry.h"

#include "Rendering/Distant/VoxelLandDistantTileRenderData.h"

uint32 FVoxelLandDistantGridGeometry::AddVertex(TArray<FDynamicMeshVertex>& Vertices, FVector2f UV, FVector2f StitchUV)
{
	FDynamicMeshVertex Vertex(FVector3f(UV.X, UV.Y, 0.0f));
	Vertex.Color = FColor::White;
	Vertex.TextureCoordinate[0] = UV;
	Vertex.TextureCoordinate[1] = StitchUV;
	Vertex.SetTangents(FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, 1.0f, 0.0f), FVector3f(0.0f, 0.0f, 1.0f));
	return static_cast<uint32>(Vertices.Add(Vertex));
}

uint32 FVoxelLandDistantGridGeometry::AddStitchVertex(
	TArray<FDynamicMeshVertex>& Vertices, FIntPoint Cells, FVector2f GridPosition, FIntPoint StitchTexel)
{
	const FVector2f UV(GridPosition.X / Cells.X, GridPosition.Y / Cells.Y);
	const FVector2f StitchUV((StitchTexel.X + 0.5f) / FMath::Max(Cells.X, Cells.Y),
		(StitchTexel.Y + 0.5f) / FVoxelLandDistantTileRenderData::StitchPageRows);
	return AddVertex(Vertices, UV, StitchUV);
}

void FVoxelLandDistantGridGeometry::Build(
	FIntPoint Cells, uint8 Edges, TArray<FDynamicMeshVertex>& Vertices, TArray<uint32>& Indices)
{
	using FLayout = FVoxelLandDistantTileRenderData;
	const int32 RowWidth = Cells.X + 1;
	const int32 RimCount = Edges ? 2 * (Cells.X + Cells.Y) : 0;
	const FVector2f NoStitchUV(-1.0f, 0.0f);
	Vertices.Reserve(RowWidth * (Cells.Y + 1) + 2 * RimCount);
	Indices.Reserve(6 * Cells.X * Cells.Y + 9 * RimCount);
	for (int32 Y = 0; Y <= Cells.Y; ++Y)
	{
		for (int32 X = 0; X <= Cells.X; ++X)
		{
			AddVertex(
				Vertices, FVector2f(static_cast<float>(X) / Cells.X, static_cast<float>(Y) / Cells.Y), NoStitchUV);
		}
	}

	for (int32 Y = 0; Y < Cells.Y; ++Y)
	{
		for (int32 X = 0; X < Cells.X; ++X)
		{
			const uint32 SW = static_cast<uint32>(X + Y * RowWidth);
			const uint32 SE = SW + 1;
			const uint32 NW = SW + RowWidth;
			const uint32 NE = NW + 1;
			const bool bHasWest = X == 0 && (Edges & FLayout::West);
			const bool bHasEast = X == Cells.X - 1 && (Edges & FLayout::East);
			const bool bHasSouth = Y == 0 && (Edges & FLayout::South);
			const bool bHasNorth = Y == Cells.Y - 1 && (Edges & FLayout::North);
			if (!bHasWest && !bHasEast && !bHasSouth && !bHasNorth)
			{
				Indices.Append({SW, SE, NE, SW, NE, NW});
				continue;
			}

			TArray<uint32, TInlineAllocator<8>> Ring;
			Ring.Add(SW);
			if (bHasSouth)
			{
				Ring.Add(AddStitchVertex(Vertices, Cells, FVector2f(X + 0.5f, Y), FIntPoint(X, 2)));
			}
			Ring.Add(SE);
			if (bHasEast)
			{
				Ring.Add(AddStitchVertex(Vertices, Cells, FVector2f(X + 1.0f, Y + 0.5f), FIntPoint(Y, 1)));
			}
			Ring.Add(NE);
			if (bHasNorth)
			{
				Ring.Add(AddStitchVertex(Vertices, Cells, FVector2f(X + 0.5f, Y + 1.0f), FIntPoint(X, 3)));
			}
			Ring.Add(NW);
			if (bHasWest)
			{
				Ring.Add(AddStitchVertex(Vertices, Cells, FVector2f(X, Y + 0.5f), FIntPoint(Y, 0)));
			}

			// Fan from an interior vertex so exact midpoint heights cannot create
			// a triangle whose XY projection folds onto a stitched edge.
			const uint32 Center =
				AddVertex(Vertices, FVector2f((X + 0.5f) / Cells.X, (Y + 0.5f) / Cells.Y), NoStitchUV);
			for (int32 Corner = 0; Corner < Ring.Num(); ++Corner)
			{
				Indices.Append({Center, Ring[Corner], Ring[(Corner + 1) % Ring.Num()]});
			}
		}
	}
}
