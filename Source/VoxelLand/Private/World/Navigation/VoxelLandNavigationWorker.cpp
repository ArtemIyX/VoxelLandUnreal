#include "VoxelLandNavigationWorker.h"

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"
#include "VoxelLandNavigationCancellation.h"

FVoxelLandNavigationWorker::FVoxelLandNavigationWorker(
	TSharedRef<const FVoxelLandCollisionField, ESPMode::ThreadSafe> InField, FVoxelLandNavigationTileLayout InLayout,
	TSharedRef<FVoxelLandNavigationCancellation, ESPMode::ThreadSafe> InCancellation, uint64 InEpoch)
	: Field(MoveTemp(InField))
	, Layout(MoveTemp(InLayout))
	, Cancellation(MoveTemp(InCancellation))
	, ConfigurationEpoch(InEpoch)
{
}

FVoxelLandNavigationJobResult FVoxelLandNavigationWorker::operator()() const
{
	using EStatus = EVoxelLandNavigationTileStatus;
	FVoxelLandNavigationJobResult Done;
	Done.ContentKey = Layout.ContentKey;
	Done.ConfigurationEpoch = ConfigurationEpoch;
	TSharedRef<FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe> Geometry =
		MakeShared<FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe>();
	Done.Result = FVoxelLandNavigationTileExtractor::Extract(*Field, Layout, *Geometry, *Cancellation);
	if (Done.Result.Status == EStatus::Ready || Done.Result.Status == EStatus::ReadyEmpty)
	{
		// Cache accounting uses allocator bytes; discard construction slack before publication.
		Geometry->VerticesQ.Shrink();
		Geometry->Indices.Shrink();
		Done.Geometry = MoveTemp(Geometry);
	}
	return Done;
}
