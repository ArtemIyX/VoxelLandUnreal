#include "VoxelLandDistantCoverageJob.h"

#include "VoxelLandDistantCoverageSnapshotBuilder.h"

FVoxelLandDistantCoverageSnapshot::FPtr FVoxelLandDistantCoverageJob::operator()() const
{
	FVoxelLandDistantCoverageRequest Inputs = Request;
	Inputs.ForegroundDraws = Foreground;
	Inputs.ReadyDistantPages = ReadyDistant;
	FVoxelLandDistantCoverageSnapshot::FPtr Result;
	if (!FVoxelLandDistantCoverageSnapshotBuilder::Build(
			Inputs, Result, [this] { return !CurrentTicket || CurrentTicket->Load() != Request.Ticket; }))
	{
		return nullptr;
	}
	return Result;
}
