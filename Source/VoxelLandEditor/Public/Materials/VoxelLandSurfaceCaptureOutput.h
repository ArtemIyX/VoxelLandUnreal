#pragma once

#include "Materials/VoxelLandSurfaceCaptureImage.h"

struct FVoxelLandSurfaceCaptureOutput
{
	FVoxelLandSurfaceCaptureImage BaseColor;
	FVoxelLandSurfaceCaptureImage Normal;
	FVoxelLandSurfaceCaptureImage Occlusion;
	FVoxelLandSurfaceCaptureImage Roughness;
	FVoxelLandSurfaceCaptureImage Metallic;
};
