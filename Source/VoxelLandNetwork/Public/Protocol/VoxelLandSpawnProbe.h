#pragma once

#include "CoreMinimal.h"
#include "VoxelLandSpawnProbe.generated.h"

USTRUCT()
struct VOXELLANDNETWORK_API FVoxelLandSpawnProbe
{
	GENERATED_BODY()

	UPROPERTY()
	FVector LogicalStart = FVector(0.0, 0.0, 500.0);

	UPROPERTY()
	double DepthCm = 800.0;

	UPROPERTY()
	double RadiusCm = 34.0;

	UPROPERTY()
	double HalfHeightCm = 88.0;

	UPROPERTY()
	double YawDegrees = 0.0;

	[[nodiscard]] bool IsValid() const;
	bool operator==(const FVoxelLandSpawnProbe& Other) const = default;
};
