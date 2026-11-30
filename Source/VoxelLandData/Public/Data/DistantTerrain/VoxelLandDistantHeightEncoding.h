#pragma once

#include "CoreMinimal.h"

struct VOXELLANDDATA_API FVoxelLandDistantHeightEncoding
{
	static constexpr double Q8PerCm = 256.0;
	static constexpr int32 MaxSourceHeightQ8 = 512000000;

	int32 MinQ8 = 0;
	int32 MaxQ8 = 0;

	[[nodiscard]] uint16 Encode(int32 HeightQ8) const;
	[[nodiscard]] double DecodeCm(uint16 Encoded) const;
	[[nodiscard]] double GetMaximumErrorCm() const;
	bool operator==(const FVoxelLandDistantHeightEncoding&) const = default;
};
