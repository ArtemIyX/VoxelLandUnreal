#include "VoxelLandRecastSurface.h"

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "VoxelLandRecastProfile.h"
#include "VoxelLandRecastTileBuilder.h"
#include "VoxelLandRecastTileProduct.h"
#include "VoxelLandRecastTileSource.h"
#include "Detour/DetourAlloc.h"
#include "Detour/DetourNavMesh.h"
#include "Detour/DetourNavMeshQuery.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

class FVoxelLandRecastSurface::FBackend final
{
public:
	dtNavMesh Mesh;
	TMap<FIntPoint, int32> ResidentBytes;
	FVoxelLandNavigationTileLayout Grid;
	FVoxelLandRecastProfile Profile;

	[[nodiscard]] bool Matches(const FVoxelLandRecastTileProduct& Tile) const;
};

FVoxelLandRecastSurface::FVoxelLandRecastSurface() = default;
FVoxelLandRecastSurface::~FVoxelLandRecastSurface() = default;

bool FVoxelLandRecastSurface::Initialize(
	const FVoxelLandRecastProfile& Profile, const FVoxelLandNavigationTileLayout& Layout, int32 MaxTiles)
{
	const FVector2d LogicalGridOrigin(double(Layout.Request.GridOrigin.X) * Layout.BaseVoxelSizeCm,
		double(Layout.Request.GridOrigin.Y) * Layout.BaseVoxelSizeCm);
	const double TileSizeCm = Layout.Request.TileSizeCells * Layout.BaseVoxelSizeCm;
	constexpr int32 MaxTileCapacity = 1024;
	constexpr int32 MaxPolysPerTile = 4096;
	if (!FMath::IsFinite(TileSizeCm) || TileSizeCm <= 0 || LogicalGridOrigin.ContainsNaN()
		|| !FMath::IsFinite(Profile.CellSizeCm) || Profile.CellSizeCm <= 0 || !FMath::IsFinite(Profile.HeightCm)
		|| Profile.HeightCm <= 0 || !FMath::IsFinite(Profile.RadiusCm) || Profile.RadiusCm < 0
		|| !FMath::IsFinite(Profile.StepHeightCm) || Profile.StepHeightCm < 0 || MaxTiles <= 0
		|| MaxTiles > MaxTileCapacity)
	{
		return false;
	}
	TUniquePtr<FBackend> Candidate = MakeUnique<FBackend>();
	dtNavMeshParams Params{};
	Params.orig[0] = LogicalGridOrigin.X;
	Params.orig[2] = LogicalGridOrigin.Y;
	Params.tileWidth = TileSizeCm;
	Params.tileHeight = TileSizeCm;
	Params.maxTiles = MaxTiles;
	Params.maxPolys = MaxPolysPerTile;
	Params.walkableHeight = Profile.HeightCm;
	Params.walkableRadius = Profile.RadiusCm;
	Params.walkableClimb = Profile.StepHeightCm;
	for (dtNavMeshResParams& Resolution : Params.resolutionParams)
	{
		Resolution.bvQuantFactor = 1.0 / Profile.CellSizeCm;
	}
	if (dtStatusFailed(Candidate->Mesh.init(&Params)))
	{
		return false;
	}
	Candidate->Grid = Layout;
	Candidate->Profile = Profile;
	Backend = MoveTemp(Candidate);
	return true;
}

bool FVoxelLandRecastSurface::FBackend::Matches(const FVoxelLandRecastTileProduct& Tile) const
{
	const FVoxelLandNavigationTileRequest& A = Grid.Request;
	const FVoxelLandNavigationTileRequest& B = Tile.Layout.Request;
	const bool bSameDomain = A.Domain.IsSet() == B.Domain.IsSet()
						  && (!A.Domain || (A.Domain->Min == B.Domain->Min && A.Domain->Max == B.Domain->Max));
	return Tile.bIsReady && Tile.Profile == Profile && Grid.BaseVoxelSizeCm == Tile.Layout.BaseVoxelSizeCm
		&& bSameDomain && A.GridOrigin == B.GridOrigin && A.GridRevision == B.GridRevision
		&& A.GenerationFingerprint == B.GenerationFingerprint && A.SampleLOD == B.SampleLOD
		&& A.TileSizeCells == B.TileSizeCells && A.MinZ == B.MinZ && A.MaxZ == B.MaxZ;
}

bool FVoxelLandRecastSurface::InstallTile(const FVoxelLandRecastTileProduct& Tile)
{
	return Backend && Backend->Matches(Tile) && InstallRawTile(Tile.Layout.Request.Tile, Tile.Bytes);
}

bool FVoxelLandRecastSurface::InstallRawTile(FIntPoint Tile, TConstArrayView<uint8> TileData)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_RecastInstallTile);
	if (!Backend || Backend->ResidentBytes.Contains(Tile))
	{
		return false;
	}
	if (TileData.IsEmpty())
	{
		return true;
	}
	if (TileData.Num() < int32(sizeof(dtMeshHeader)))
	{
		return false;
	}
	dtMeshHeader Header{};
	FMemory::Memcpy(&Header, TileData.GetData(), sizeof(Header));
	if (Header.x != Tile.X || Header.y != Tile.Y || Header.layer != 0 || Header.polyCount <= 0
		|| Header.polyCount > Backend->Mesh.getParams()->maxPolys)
	{
		return false;
	}
	uint8* Bytes = static_cast<uint8*>(dtAlloc(TileData.Num(), DT_ALLOC_PERM_TILE_DATA));
	if (!Bytes)
	{
		return false;
	}
	FMemory::Memcpy(Bytes, TileData.GetData(), TileData.Num());
	const dtStatus Installed = Backend->Mesh.addTile(Bytes, TileData.Num(), DT_TILE_FREE_DATA, 0, nullptr);
	if (dtStatusFailed(Installed))
	{
		dtFree(Bytes, DT_ALLOC_PERM_TILE_DATA);
		return false;
	}
	Backend->ResidentBytes.Add(Tile, TileData.Num());
	return true;
}

void FVoxelLandRecastSurface::RemoveTile(FIntPoint Tile)
{
	if (!Backend)
	{
		return;
	}
	const dtTileRef Ref = Backend->Mesh.getTileRefAt(Tile.X, Tile.Y, 0);
	if (Ref && dtStatusSucceed(Backend->Mesh.removeTile(Ref, nullptr, nullptr)))
	{
		Backend->ResidentBytes.Remove(Tile);
	}
}

bool FVoxelLandRecastSurface::FindPath(
	const FVector3d& Start, const FVector3d& Goal, const FVector3d& Projection, TArray<FVector3d>& OutPath) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_RecastFindLocalPath);
	constexpr int32 MaxNodes = 2048;
	constexpr uint16 WalkableFlag = 1;
	if (!Backend || Start.ContainsNaN() || Goal.ContainsNaN() || Projection.ContainsNaN() || Projection.X <= 0
		|| Projection.Y <= 0 || Projection.Z <= 0)
	{
		return false;
	}

	dtNavMeshQuery Query;
	if (dtStatusFailed(Query.init(&Backend->Mesh, MaxNodes)))
	{
		return false;
	}
	dtQueryFilter Filter(false);
	Filter.setIncludeFlags(WalkableFlag);
	const dtReal StartPoint[3] = {Start.X, Start.Z, Start.Y};
	const dtReal GoalPoint[3] = {Goal.X, Goal.Z, Goal.Y};
	const dtReal Extents[3] = {Projection.X, Projection.Z, Projection.Y};
	dtPolyRef StartRef = 0;
	dtPolyRef GoalRef = 0;
	dtReal ProjectedStart[3];
	dtReal ProjectedGoal[3];
	if (dtStatusFailed(Query.findNearestPoly(StartPoint, Extents, &Filter, &StartRef, ProjectedStart))
		|| dtStatusFailed(Query.findNearestPoly(GoalPoint, Extents, &Filter, &GoalRef, ProjectedGoal)) || !StartRef
		|| !GoalRef)
	{
		return false;
	}

	dtQueryResult Corridor;
	const dtReal CostLimit = TNumericLimits<dtReal>::Max();
	const dtStatus Status =
		Query.findPath(StartRef, GoalRef, ProjectedStart, ProjectedGoal, CostLimit, &Filter, Corridor, nullptr);
	if (dtStatusFailed(Status) || Corridor.size() == 0 || Corridor.getRef(Corridor.size() - 1) != GoalRef)
	{
		return false;
	}
	TArray<dtPolyRef> PolygonRefs;
	PolygonRefs.SetNumUninitialized(Corridor.size());
	Corridor.copyRefs(PolygonRefs.GetData(), PolygonRefs.Num());
	dtQueryResult StraightPath;
	const dtStatus StraightStatus =
		Query.findStraightPath(ProjectedStart, ProjectedGoal, PolygonRefs.GetData(), PolygonRefs.Num(), StraightPath);
	if (dtStatusFailed(StraightStatus) || StraightPath.size() == 0
		|| !(StraightPath.getFlag(StraightPath.size() - 1) & DT_STRAIGHTPATH_END))
	{
		return false;
	}

	OutPath.Reset(StraightPath.size());
	for (int32 Index = 0; Index < StraightPath.size(); ++Index)
	{
		const dtReal* Point = StraightPath.getPos(Index);
		OutPath.Emplace(Point[0], Point[2], Point[1]);
	}
	return true;
}

int64 FVoxelLandRecastSurface::GetResidentTileBytes() const
{
	int64 Bytes = 0;
	if (Backend)
	{
		for (const TPair<FIntPoint, int32>& Item : Backend->ResidentBytes)
		{
			Bytes += Item.Value;
		}
	}
	return Bytes;
}
