#include "Data/DistantTerrain/VoxelLandDistantHeightEncoding.h"

uint16 FVoxelLandDistantHeightEncoding::Encode(const int32 HeightQ8) const
{
	const int64 Span = static_cast<int64>(MaxQ8) - MinQ8;
	if (Span <= 0)
	{
		return 0;
	}
	const int64 Offset = static_cast<int64>(FMath::Clamp(HeightQ8, MinQ8, MaxQ8)) - MinQ8;
	return static_cast<uint16>((Offset * MAX_uint16 + Span / 2) / Span);
}

double FVoxelLandDistantHeightEncoding::DecodeCm(const uint16 Encoded) const
{
	const double Span = static_cast<double>(MaxQ8) - MinQ8;
	return (MinQ8 + Span * (static_cast<double>(Encoded) / MAX_uint16)) / Q8PerCm;
}

double FVoxelLandDistantHeightEncoding::GetMaximumErrorCm() const
{
	return (static_cast<double>(MaxQ8) - MinQ8) / (2.0 * MAX_uint16 * Q8PerCm);
}
