#include "VoxelLandRecastTileBuilder.h"

#include "VoxelLandRecastProfile.h"
#include "VoxelLandRecastTileSource.h"
#include "Detour/DetourAlloc.h"
#include "Detour/DetourNavMeshBuilder.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Recast/Recast.h"

#include <memory>

bool FVoxelLandRecastTileBuilder::Build(
	const FVoxelLandRecastTileSource& Source, const FVoxelLandRecastProfile& Profile, TArray<uint8>& OutBytes)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_RecastBuildTile);
	constexpr int32 MaxRasterCells = 512;
	constexpr int32 MaxInputVertices = 1 << 20;
	constexpr int32 MaxInputIndices = 1 << 22;
	constexpr int32 RasterMargin = 3;
	constexpr int32 MinAgentHeightCells = 3;
	constexpr int32 MaxAgentRadiusCells = 63;
	constexpr int32 MaxPolygonVertices = 6;
	constexpr uint16 WalkableFlag = 1;
	constexpr double ContourMaxError = 1.3;
	if (!Source.Core.IsValid || !Source.Padded.IsValid || Source.Core.Min.ContainsNaN() || Source.Core.Max.ContainsNaN()
		|| Source.Padded.Min.ContainsNaN() || Source.Padded.Max.ContainsNaN()
		|| Source.Vertices.Num() > MaxInputVertices || Source.Indices.Num() > MaxInputIndices
		|| (Source.Indices.Num() % 3) != 0 || !FMath::IsFinite(Profile.MaxSlopeDegrees) || Profile.MaxSlopeDegrees < 0
		|| Profile.MaxSlopeDegrees >= 90 || !FMath::IsFinite(Profile.CellSizeCm) || Profile.CellSizeCm <= 0
		|| !FMath::IsFinite(Profile.CellHeightCm) || Profile.CellHeightCm <= 0)
	{
		return false;
	}

	const double CellsX = Source.Core.GetSize().X / Profile.CellSizeCm;
	const double CellsY = Source.Core.GetSize().Y / Profile.CellSizeCm;
	const double Radius = Profile.RadiusCm / Profile.CellSizeCm;
	const double Height = Profile.HeightCm / Profile.CellHeightCm;
	const double Climb = Profile.StepHeightCm / Profile.CellHeightCm;
	const double Vertical = Source.Core.GetSize().Z / Profile.CellHeightCm;
	if (!FMath::IsFinite(Radius) || Radius < 0 || Radius > MaxAgentRadiusCells || !FMath::IsFinite(Height)
		|| Height <= 0 || Height > RC_SPAN_MAX_HEIGHT || !FMath::IsFinite(Climb) || Climb < 0
		|| Climb > RC_SPAN_MAX_HEIGHT || !FMath::IsFinite(Vertical) || Vertical < 1 || Vertical >= RC_SPAN_MAX_HEIGHT
		|| !FMath::IsFinite(CellsX) || CellsX < 1 || CellsX > MaxRasterCells || !FMath::IsFinite(CellsY) || CellsY < 1
		|| CellsY > MaxRasterCells)
	{
		return false;
	}

	const int32 CoreWidth = FMath::RoundToInt(CellsX);
	const int32 CoreHeight = FMath::RoundToInt(CellsY);
	const int32 AgentRadius = FMath::CeilToInt(Radius);
	const int32 AgentHeight = FMath::Max(MinAgentHeightCells, FMath::CeilToInt(Height));
	const int32 AgentClimb = FMath::FloorToInt(Climb);
	const int32 Border = AgentRadius + RasterMargin;
	const int32 RasterWidth = CoreWidth + 2 * Border;
	const int32 RasterHeight = CoreHeight + 2 * Border;
	const double Padding = Border * Profile.CellSizeCm;
	const rcReal Min[3] = {Source.Core.Min.X - Padding, Source.Core.Min.Z, Source.Core.Min.Y - Padding};
	const rcReal Max[3] = {Source.Core.Max.X + Padding, Source.Core.Max.Z, Source.Core.Max.Y + Padding};
	if (!FMath::IsNearlyEqual(CellsX, double(CoreWidth)) || !FMath::IsNearlyEqual(CellsY, double(CoreHeight))
		|| RasterWidth > MaxRasterCells || RasterHeight > MaxRasterCells || Source.Padded.Min.X > Min[0]
		|| Source.Padded.Min.Y > Min[2] || Source.Padded.Min.Z > Min[1] || Source.Padded.Max.X < Max[0]
		|| Source.Padded.Max.Y < Max[2] || Source.Padded.Max.Z < Max[1])
	{
		return false;
	}

	if (Source.Indices.IsEmpty())
	{
		OutBytes.Reset();
		return true;
	}

	TArray<rcReal> Positions;
	Positions.Reserve(Source.Vertices.Num() * 3);
	for (const FVector3d& Vertex : Source.Vertices)
	{
		if (Vertex.ContainsNaN())
		{
			return false;
		}
		Positions.Add(Vertex.X);
		Positions.Add(Vertex.Z);
		Positions.Add(Vertex.Y);
	}

	TArray<int32> Triangles;
	Triangles.Reserve(Source.Indices.Num());
	for (int32 Offset = 0; Offset < Source.Indices.Num(); Offset += 3)
	{
		const int32 A = Source.Indices[Offset];
		const int32 B = Source.Indices[Offset + 1];
		const int32 C = Source.Indices[Offset + 2];
		if (!Source.Vertices.IsValidIndex(A) || !Source.Vertices.IsValidIndex(B) || !Source.Vertices.IsValidIndex(C))
		{
			return false;
		}
		// Swapping Y and Z changes handedness. Preserve the field's outward normal.
		Triangles.Add(A);
		Triangles.Add(C);
		Triangles.Add(B);
	}

	rcContext Context(false);
	std::unique_ptr<rcHeightfield, decltype(&rcFreeHeightField)> Field(rcAllocHeightfield(), rcFreeHeightField);
	std::unique_ptr<rcCompactHeightfield, decltype(&rcFreeCompactHeightfield)> Compact(
		rcAllocCompactHeightfield(), rcFreeCompactHeightfield);
	std::unique_ptr<rcContourSet, decltype(&rcFreeContourSet)> Contours(rcAllocContourSet(), rcFreeContourSet);
	std::unique_ptr<rcPolyMesh, decltype(&rcFreePolyMesh)> Mesh(rcAllocPolyMesh(), rcFreePolyMesh);
	if (!Field || !Compact || !Contours || !Mesh
		|| !rcCreateHeightfield(
			&Context, *Field, RasterWidth, RasterHeight, Min, Max, Profile.CellSizeCm, Profile.CellHeightCm))
	{
		return false;
	}

	const int32 TriangleCount = Triangles.Num() / 3;
	TArray<uint8> Areas;
	Areas.Init(RC_NULL_AREA, TriangleCount);
	rcMarkWalkableTriangles(&Context, Profile.MaxSlopeDegrees, Positions.GetData(), Source.Vertices.Num(),
		Triangles.GetData(), TriangleCount, Areas.GetData());
	rcRasterizeTriangles(&Context, Positions.GetData(), Source.Vertices.Num(), Triangles.GetData(), Areas.GetData(),
		TriangleCount, *Field, AgentClimb);
	rcFilterLedgeSpans(
		&Context, AgentHeight, AgentClimb, RC_SLOPE_FILTER_RECAST, Profile.StepHeightCm, Profile.CellHeightCm, *Field);
	rcFilterWalkableLowHeightSpans(&Context, AgentHeight, *Field);
	// Clearance beyond the captured vertical window is unknown.
	const int32 CeilingCell = FMath::FloorToInt(Vertical);
	bool bHasWalkableSpan = false;
	for (int32 Index = 0; Index < RasterWidth * RasterHeight; ++Index)
	{
		rcSpan* Top = Field->spans[Index];
		if (!Top)
		{
			continue;
		}
		while (Top->next)
		{
			bHasWalkableSpan |= Top->data.area != RC_NULL_AREA;
			Top = Top->next;
		}
		if (CeilingCell - static_cast<int32>(Top->data.smax) < AgentHeight)
		{
			Top->data.area = RC_NULL_AREA;
		}
		bHasWalkableSpan |= Top->data.area != RC_NULL_AREA;
	}
	if (!bHasWalkableSpan)
	{
		OutBytes.Reset();
		return true;
	}
	if (!rcBuildCompactHeightfield(&Context, AgentHeight, AgentClimb, *Field, *Compact)
		|| !rcErodeWalkableArea(&Context, AgentRadius, *Compact)
		|| !rcBuildRegionsMonotone(&Context, *Compact, {Border, Border}, 0, 0)
		|| !rcBuildContours(&Context, *Compact, ContourMaxError, 0, *Contours)
		|| !rcBuildPolyMesh(&Context, *Contours, MaxPolygonVertices, *Mesh))
	{
		return false;
	}
	if (Mesh->npolys == 0)
	{
		OutBytes.Reset();
		return true;
	}

	for (int32 Index = 0; Index < Mesh->npolys; ++Index)
	{
		Mesh->flags[Index] = WalkableFlag;
	}
	dtNavMeshCreateParams Params{};
	Params.verts = Mesh->verts;
	Params.vertCount = Mesh->nverts;
	Params.polys = Mesh->polys;
	Params.polyFlags = Mesh->flags;
	Params.polyAreas = Mesh->areas;
	Params.polyCount = Mesh->npolys;
	Params.nvp = Mesh->nvp;
	Params.tileX = Source.Tile.X;
	Params.tileY = Source.Tile.Y;
	Params.walkableHeight = Profile.HeightCm;
	Params.walkableRadius = Profile.RadiusCm;
	Params.walkableClimb = Profile.StepHeightCm;
	Params.cs = Profile.CellSizeCm;
	Params.ch = Profile.CellHeightCm;
	Params.buildBvTree = true;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		Params.bmin[Axis] = Mesh->bmin[Axis];
		Params.bmax[Axis] = Mesh->bmax[Axis];
	}

	uint8* Bytes = nullptr;
	int32 Size = 0;
	if (!dtCreateNavMeshData(&Params, &Bytes, &Size))
	{
		return false;
	}
	OutBytes.Reset(Size);
	OutBytes.Append(Bytes, Size);
	dtFree(Bytes, DT_ALLOC_PERM_TILE_DATA);
	return true;
}
