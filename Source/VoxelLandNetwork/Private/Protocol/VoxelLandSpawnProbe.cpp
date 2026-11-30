#include "Protocol/VoxelLandSpawnProbe.h"

bool FVoxelLandSpawnProbe::IsValid() const
{
	constexpr double MaxLogicalCoordinateCm = 1.0e13;
	constexpr double MaxDepthCm = 100000.0;
	constexpr double MaxRadiusCm = 500.0;
	constexpr double MaxHalfHeightCm = 1000.0;
	constexpr double MaxYawDegrees = 360.0;
	return !LogicalStart.ContainsNaN() && LogicalStart.GetAbsMax() <= MaxLogicalCoordinateCm && FMath::IsFinite(DepthCm)
		&& DepthCm > 0.0 && DepthCm <= MaxDepthCm && FMath::IsFinite(RadiusCm) && RadiusCm > 0.0
		&& RadiusCm <= MaxRadiusCm && FMath::IsFinite(HalfHeightCm) && HalfHeightCm >= RadiusCm
		&& HalfHeightCm <= MaxHalfHeightCm && FMath::IsFinite(YawDegrees) && FMath::Abs(YawDegrees) <= MaxYawDegrees;
}
