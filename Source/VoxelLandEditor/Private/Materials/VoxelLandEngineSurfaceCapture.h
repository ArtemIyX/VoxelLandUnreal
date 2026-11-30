#pragma once

#include "Materials/IVoxelLandSurfaceCaptureBackend.h"

class FVoxelLandEngineSurfaceCapture final : public IVoxelLandSurfaceCaptureBackend
{
public:
	virtual FName GetProfile() const override;
	virtual bool Capture(const FVoxelLandSurfaceBakeValidation& Input, FVoxelLandSurfaceCaptureOutput& Out,
		TFunctionRef<bool()> IsCancelled, FText& Error) override;
};
