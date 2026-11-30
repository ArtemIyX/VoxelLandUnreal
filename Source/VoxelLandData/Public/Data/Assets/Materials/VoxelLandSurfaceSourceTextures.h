#pragma once

#include "CoreMinimal.h"

class UTexture2D;

struct FVoxelLandSurfaceSourceTextures
{
	UTexture2D* BaseColor = nullptr;
	UTexture2D* Normal = nullptr;
	UTexture2D* ORMH = nullptr;
};
