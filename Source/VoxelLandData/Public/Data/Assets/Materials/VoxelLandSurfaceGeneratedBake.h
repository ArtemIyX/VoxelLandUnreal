#pragma once

#include "Data/Assets/Materials/VoxelLandSurfaceBakeSpec.h"
#include "VoxelLandSurfaceGeneratedBake.generated.h"

class UTexture2D;

USTRUCT()
struct VOXELLANDDATA_API FVoxelLandSurfaceGeneratedBake
{
	GENERATED_BODY()

	static constexpr int32 CurrentVersion = 1;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	int32 Version = 0;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FGuid InputFingerprint;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FGuid OutputFingerprint;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FName CaptureProfile;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FVoxelLandSurfaceBakeSpec Spec;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UTexture2D> BaseColor;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UTexture2D> Normal;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UTexture2D> ORMH;
};
