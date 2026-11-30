#include "Generation/Navigation/VoxelLandNavigationCoarseRouter.h"

#include "Data/Navigation/VoxelLandNavigationCoarseNode.h"
#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FVoxelLandNavigationCoarseNode FVoxelLandNavigationCoarseRouter::SampleTile(
	const FVoxelLandNavigationTileGeometry& Geometry)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_NavigationCoarseSample);
	const FVoxelLandNavigationTileLayout& Layout = Geometry.Layout;
	FVoxelLandNavigationCoarseNode Node;
	if (Geometry.CoreIndexCount < 0 || Geometry.CoreIndexCount > Geometry.Indices.Num() || Geometry.CoreIndexCount % 3
		|| !FMath::IsFinite(Layout.BaseVoxelSizeCm) || Layout.BaseVoxelSizeCm <= 0)
	{
		return Node;
	}

	const FVector3d Origin = Layout.GetLogicalOriginCm();
	const FVector3d Low(Layout.CoreBounds.Min - Layout.OriginLattice);
	const FVector3d High(Layout.CoreBounds.Max - Layout.OriginLattice);
	const FVector3d Center = (Low + High) * (Layout.BaseVoxelSizeCm * 0.5);
	double Highest = TNumericLimits<double>::Lowest();
	for (int32 Index = 0; Index < Geometry.CoreIndexCount; Index += 3)
	{
		const uint32 AIndex = Geometry.Indices[Index];
		const uint32 BIndex = Geometry.Indices[Index + 1];
		const uint32 CIndex = Geometry.Indices[Index + 2];
		const uint32 Num = static_cast<uint32>(Geometry.VerticesQ.Num());
		if (AIndex >= Num || BIndex >= Num || CIndex >= Num)
		{
			return {};
		}
		const FVector3d A = Geometry.GetLocalVertexCm(static_cast<int32>(AIndex));
		const FVector3d AB = Geometry.GetLocalVertexCm(static_cast<int32>(BIndex)) - A;
		const FVector3d AC = Geometry.GetLocalVertexCm(static_cast<int32>(CIndex)) - A;
		const FVector3d ToCenter = Center - A;
		const double Area = AB.X * AC.Y - AB.Y * AC.X;
		if (Area <= 0.0)
		{
			continue;
		}
		const double AlongAB = ToCenter.X * AC.Y - ToCenter.Y * AC.X;
		const double AlongAC = AB.X * ToCenter.Y - AB.Y * ToCenter.X;
		if (AlongAB >= 0.0 && AlongAC >= 0.0 && AlongAB + AlongAC <= Area)
		{
			const double Z = A.Z + (AB.Z * AlongAB + AC.Z * AlongAC) / Area;
			Highest = FMath::Max(Highest, Z);
			Node.bHasSurface = true;
		}
	}
	if (Node.bHasSurface)
	{
		Node.AnchorCm = FVector3d(Center.X, Center.Y, Highest) + Origin;
	}
	return Node;
}
