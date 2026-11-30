#include "Session/VoxelLandSpawnSolver.h"

#include "Data/Collision/VoxelLandCapsuleSweepRequest.h"
#include "Data/Collision/VoxelLandCapsuleSweepResult.h"
#include "Generation/Collision/VoxelLandSdfCollision.h"
#include "Protocol/VoxelLandSpawnProbe.h"
#include "World/Collision/VoxelLandCollisionWorldView.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FBox FVoxelLandSpawnSolver::GetLogicalBounds(const FVoxelLandSpawnProbe& Probe)
{
	const FVoxelLandCapsuleSweepRequest Defaults;
	const double Horizontal = Probe.RadiusCm + Defaults.SkinCm;
	const double Vertical = Probe.HalfHeightCm + Defaults.SkinCm + Defaults.ContactToleranceCm;
	const FVector Extents(Horizontal, Horizontal, Vertical);
	return FBox(Probe.LogicalStart - FVector(0.0, 0.0, Probe.DepthCm) - Extents, Probe.LogicalStart + Extents);
}

bool FVoxelLandSpawnSolver::FindClearSupport(
	const FVoxelLandSpawnProbe& Probe, const FVoxelLandCollisionWorldView& View, FTransform& OutTransform)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_SolveSpawnPose);
	if (!View.Field || !Probe.IsValid())
	{
		return false;
	}
	FVoxelLandCapsuleSweepRequest Sweep;
	Sweep.Start = Probe.LogicalStart;
	Sweep.End = Probe.LogicalStart - FVector(0.0, 0.0, Probe.DepthCm);
	Sweep.RadiusCm = Probe.RadiusCm;
	Sweep.HalfHeightCm = Probe.HalfHeightCm;
	const FVoxelLandCapsuleSweepResult Support = FVoxelLandSdfCollision::SweepCapsule(*View.Field, Sweep);
	constexpr double MinWalkableNormalZ = 0.7;
	if (Support.Status != EVoxelLandCapsuleSweepStatus::Contact || Support.Normal.Z < MinWalkableNormalZ)
	{
		return false;
	}

	FVoxelLandCapsuleSweepRequest Clearance = Sweep;
	Clearance.Start =
		FMath::Lerp(Sweep.Start, Sweep.End, Support.LastSafeTime) + FVector(0.0, 0.0, Sweep.ContactToleranceCm);
	Clearance.End = Clearance.Start;
	if (FVoxelLandSdfCollision::OverlapCapsule(*View.Field, Clearance).Status != EVoxelLandCapsuleSweepStatus::Clear)
	{
		return false;
	}
	const FVector Local = Clearance.Start - FVector(View.OriginLocation);
	OutTransform = FTransform(FRotator(0.0, Probe.YawDegrees, 0.0), Local);
	return true;
}
