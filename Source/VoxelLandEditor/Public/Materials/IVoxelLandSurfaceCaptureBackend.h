#pragma once

#include "CoreMinimal.h"

struct FVoxelLandSurfaceBakeValidation;
struct FVoxelLandSurfaceCaptureOutput;

class IVoxelLandSurfaceCaptureBackend
{
public:
	virtual ~IVoxelLandSurfaceCaptureBackend() = default;
	[[nodiscard]] virtual FName GetProfile() const = 0;
	[[nodiscard]] virtual bool Capture(const FVoxelLandSurfaceBakeValidation& Input,
		FVoxelLandSurfaceCaptureOutput& Out, TFunctionRef<bool()> IsCancelled, FText& Error) = 0;
};
