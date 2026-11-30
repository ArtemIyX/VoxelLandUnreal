#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "VoxelLandNavigationSurfaceBuilder.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FVoxelLandNavigationTileResult FVoxelLandNavigationTileExtractor::Extract(const FVoxelLandCollisionField& Field,
	const FVoxelLandNavigationTileLayout& Layout, FVoxelLandNavigationTileGeometry& Out,
	TFunctionRef<bool()> IsCancelled)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_ExtractNavigationTile);
	if (IsCancelled())
	{
		return {EStatus::Cancelled, {}, {}};
	}
	FVoxelLandNavigationTileGeometry Candidate;
	const FVoxelLandNavigationTileResult Validation = ValidateLayout(Field, Layout, Candidate.Layout);
	if (Validation.Status != EStatus::Ready)
	{
		return Validation;
	}
	if (!Candidate.Layout.AlignedDomain.IsSet())
	{
		// Even without an explicit zone, the field can identify its wholly exterior synthetic air.
		TArray<FVoxelLandChunkKey> Keys;
		const FVoxelLandNavigationTileResult Sources = CollectResolvedSourceKeys(Field, Candidate.Layout, Keys);
		if (Sources.Status != EStatus::Ready)
		{
			return Sources;
		}
	}

	FVoxelLandNavigationTileResult Result;
	{
		FVoxelLandNavigationSurfaceBuilder Builder(Field, Candidate.Layout);
		Result = Builder.Build(Candidate, IsCancelled);
	}
	if (Result.Status != EStatus::Ready && Result.Status != EStatus::ReadyEmpty)
	{
		return Result;
	}
	const TOptional<uint64> Fingerprint = HashGeometry(Candidate, IsCancelled);
	if (!Fingerprint.IsSet() || IsCancelled())
	{
		return {EStatus::Cancelled, {}, {}};
	}
	Candidate.GeometryHash = Fingerprint.GetValue();
	Out = MoveTemp(Candidate);
	return Result;
}
