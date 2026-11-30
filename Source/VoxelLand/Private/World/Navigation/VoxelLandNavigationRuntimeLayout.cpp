#include "VoxelLandNavigationRuntime.h"

#include "Data/Field/Chunks/VoxelLandChunkData.h"
#include "Data/World/Streaming/VoxelLandWorldState.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"
#include "World/VoxelLandWorld.h"

class FVoxelLandNavigationDomain final
{
public:
	static TOptional<FVoxelLandNavigationLatticeBounds> Resolve(const FVoxelLandGenerator& Generator)
	{
		if (const TOptional<FVoxelLandDensityBounds>& Density = Generator.GetDirectDensityBounds(); Density.IsSet())
		{
			constexpr int64 Width = FVoxelLandChunkData::Cells;
			return FVoxelLandNavigationLatticeBounds{
				FInt64Vector(Density->MinChunk) * Width, FInt64Vector(Density->MaxChunkExclusive) * Width};
		}
		if (Generator.GetM4HeightGrid().IsValid())
		{
			FVoxelLandDensityBounds Height;
			if (!Generator.GetCompletedHeightChunkBounds(Height))
			{
				return FVoxelLandNavigationLatticeBounds();
			}
			constexpr int64 Width = FVoxelLandChunkData::Cells;
			return FVoxelLandNavigationLatticeBounds{
				FInt64Vector(Height.MinChunk) * Width, FInt64Vector(Height.MaxChunkExclusive) * Width};
		}
		return {};
	}

	static bool Restrict(FVoxelLandNavigationLatticeBounds& Bounds, const FVoxelLandNavigationLatticeBounds& Zone)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Bounds.Min[Axis] = FMath::Max(Bounds.Min[Axis], Zone.Min[Axis]);
			Bounds.Max[Axis] = FMath::Min(Bounds.Max[Axis], Zone.Max[Axis]);
			if (Bounds.Min[Axis] >= Bounds.Max[Axis])
			{
				return false;
			}
		}
		return true;
	}

	static bool Equals(
		const TOptional<FVoxelLandNavigationLatticeBounds>& A, const TOptional<FVoxelLandNavigationLatticeBounds>& B)
	{
		return A.IsSet() == B.IsSet() && (!A.IsSet() || (A->Min == B->Min && A->Max == B->Max));
	}
};

FVoxelLandNavigationTileResult FVoxelLandNavigationRuntime::ResolveRequest(
	const AVoxelLandWorld& World, const FVoxelLandNavigationTileRequest& Request, FVoxelLandNavigationTileLayout& Out)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	const FVoxelLandGenerator& Generator = *World.State->Generator;
	const uint64 GenerationFingerprint = World.State->GenerationEvidence->GenerationFingerprint;
	if (Request.GenerationFingerprint != 0 && Request.GenerationFingerprint != GenerationFingerprint)
	{
		return {EStatus::Stale, TEXT("Navigation demand refers to a different terrain generation."), {}};
	}
	if (Request.SampleLOD > 1)
	{
		return {EStatus::UnsupportedResolution, TEXT("Navigation tiles support sample LOD 0 and 1."), {}};
	}
	if (Request.MinZ >= Request.MaxZ)
	{
		return {EStatus::Failed, TEXT("Invalid navigation vertical window."), {}};
	}
	if (Request.Domain.IsSet()
		&& (Request.Domain->Min.X >= Request.Domain->Max.X || Request.Domain->Min.Y >= Request.Domain->Max.Y
			|| Request.Domain->Min.Z >= Request.Domain->Max.Z))
	{
		return {EStatus::Failed, TEXT("Invalid navigation zone boundary."), {}};
	}

	FVoxelLandNavigationTileRequest Effective = Request;
	Effective.GenerationFingerprint = GenerationFingerprint;
	Effective.Priority = 0;
	TOptional<FVoxelLandNavigationLatticeBounds> Domain = FVoxelLandNavigationDomain::Resolve(Generator);
	if (Domain.IsSet())
	{
		if (Request.Domain.IsSet()
			&& !FVoxelLandNavigationDomain::Restrict(Domain.GetValue(), Request.Domain.GetValue()))
		{
			return {EStatus::OutsideDomain, {}, {}};
		}
		const FVoxelLandNavigationLatticeBounds& Bounds = Domain.GetValue();
		if (Bounds.Min.X >= Bounds.Max.X || Bounds.Min.Y >= Bounds.Max.Y || Bounds.Min.Z >= Bounds.Max.Z
			|| Bounds.Min.Z >= Request.MaxZ || Bounds.Max.Z <= Request.MinZ)
		{
			return {EStatus::OutsideDomain, {}, {}};
		}
		Effective.Domain = MoveTemp(Domain);
	}
	return FVoxelLandNavigationTileExtractor::Resolve(Effective, Generator.GetProfile().VoxelSizeCm, Out);
}

bool FVoxelLandNavigationRuntime::HasSameContent(
	const FVoxelLandNavigationTileLayout& A, const FVoxelLandNavigationTileLayout& B)
{
	const FVoxelLandNavigationTileRequest& Left = A.Request;
	const FVoxelLandNavigationTileRequest& Right = B.Request;
	return A.BaseVoxelSizeCm == B.BaseVoxelSizeCm && Left.GridOrigin == Right.GridOrigin && Left.Tile == Right.Tile
		&& Left.TileSizeCells == Right.TileSizeCells && Left.MinZ == Right.MinZ && Left.MaxZ == Right.MaxZ
		&& Left.BorderCells == Right.BorderCells && Left.SampleLOD == Right.SampleLOD
		&& Left.GridRevision == Right.GridRevision && Left.GenerationFingerprint == Right.GenerationFingerprint
		&& FVoxelLandNavigationDomain::Equals(Left.Domain, Right.Domain);
}
