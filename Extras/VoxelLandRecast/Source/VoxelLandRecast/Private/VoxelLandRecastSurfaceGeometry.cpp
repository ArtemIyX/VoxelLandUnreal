#include "VoxelLandRecastSurface.h"

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "VoxelLandRecastProfile.h"
#include "VoxelLandRecastTileBuilder.h"
#include "VoxelLandRecastTileProduct.h"
#include "VoxelLandRecastTileSource.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

bool FVoxelLandRecastSurface::BuildTile(const FVoxelLandNavigationTileGeometry& Geometry,
	const FVoxelLandRecastProfile& Profile, FVoxelLandRecastTileProduct& Out)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_RecastTileGeometryConversion);
	constexpr int32 MaxElements = 1 << 20;
	const FVoxelLandNavigationTileLayout& Layout = Geometry.Layout;
	if (!FMath::IsFinite(Layout.BaseVoxelSizeCm) || Layout.BaseVoxelSizeCm <= 0 || Layout.Request.BorderCells < 0
		|| Geometry.CoreIndexCount < 0 || Geometry.CoreIndexCount > Geometry.Indices.Num()
		|| Geometry.VerticesQ.Num() > MaxElements || Geometry.Indices.Num() > MaxElements)
	{
		return false;
	}

	const double Base = Layout.BaseVoxelSizeCm;
	const FVector3d Origin = Layout.GetLogicalOriginCm();
	TArray<FVector3d> Vertices;
	Vertices.Reserve(Geometry.VerticesQ.Num());
	for (int32 Index = 0; Index < Geometry.VerticesQ.Num(); ++Index)
	{
		Vertices.Add(Origin + Geometry.GetLocalVertexCm(Index));
	}
	TArray<int32> Indices;
	Indices.Reserve(Geometry.Indices.Num());
	for (const uint32 Index : Geometry.Indices)
	{
		if (Index >= static_cast<uint32>(Vertices.Num()))
		{
			return false;
		}
		Indices.Add(static_cast<int32>(Index));
	}

	FVoxelLandRecastTileSource Source;
	Source.Tile = Layout.Request.Tile;
	Source.Core =
		FBox3d(FVector3d(Layout.NominalCoreBounds.Min) * Base, FVector3d(Layout.NominalCoreBounds.Max) * Base);
	const double Padding = Layout.Request.BorderCells * Base;
	const FVector3d HorizontalPadding(Padding, Padding, 0.0);
	// The exporter omits known exterior geometry at a clipped zone boundary.
	Source.Padded = FBox3d(Source.Core.Min - HorizontalPadding, Source.Core.Max + HorizontalPadding);
	Source.Vertices = Vertices;
	Source.Indices = Indices;

	FVoxelLandRecastTileProduct Product;
	if (!FVoxelLandRecastTileBuilder::Build(Source, Profile, Product.Bytes))
	{
		return false;
	}
	Product.Profile = Profile;
	Product.Layout = Layout;
	Product.bIsReady = true;
	Out = MoveTemp(Product);
	return true;
}
