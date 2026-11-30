#pragma once

#include "CoreMinimal.h"

struct FVoxelLandDistantCoverageInput;
struct FVoxelLandDistantCoveragePage;

class VOXELLANDALGO_API FVoxelLandDistantCoverage final
{
public:
	static constexpr int32 MaxAxis = 512;

	[[nodiscard]] static bool Build(
		const FVoxelLandDistantCoverageInput& Input, FVoxelLandDistantCoveragePage& OutPage);
	[[nodiscard]] static bool IsOpaqueForeground(const FVoxelLandDistantCoveragePage& Page, const FIntRect& Cells);

private:
	static constexpr int32 StraightStep = 3;
	static constexpr int32 DiagonalStep = 4;
	static constexpr int32 UnknownDistance = MaxAxis * DiagonalStep;

	[[nodiscard]] static bool IsValid(const FVoxelLandDistantCoverageInput& Input);
	[[nodiscard]] static int32 DistanceAt(TConstArrayView<int32> Distances, FIntPoint Size, FIntPoint Cell);
	static void UpdateDistances(TArrayView<int32> Distances, FIntPoint Size, int32 Direction);
	[[nodiscard]] static uint8 ForegroundWeight(const FVoxelLandDistantCoverageInput& Input, int32 Distance);
};
