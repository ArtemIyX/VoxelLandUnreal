#pragma once

#include "CoreMinimal.h"
#include "Data/Assets/Materials/VoxelLandSurfaceGeneratedBake.h"
#include "Data/Assets/Materials/VoxelLandSurfaceMaterialRecipe.h"
#include "Data/Assets/Materials/VoxelLandSurfaceSourceMode.h"
#include "Engine/DataAsset.h"
#include "VoxelLandSurfaceMaterial.generated.h"

class UTexture2D;
struct FVoxelLandSurfaceSourceTextures;

UCLASS(BlueprintType, HideDropdown, meta = (DisplayName = "Surface Material"))
class VOXELLANDDATA_API UVoxelLandSurfaceMaterial final : public UDataAsset
{
	GENERATED_BODY()

public:
	static constexpr double MinTilePeriodCm = 1.0;
	static constexpr double MaxTilePeriodCm = 1000000.0;

	UPROPERTY(VisibleAnywhere, Category = "Identity")
	FGuid SurfaceId;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Source")
	EVoxelLandSurfaceSourceMode SourceMode = EVoxelLandSurfaceSourceMode::Textures;

	UPROPERTY(EditAnywhere, Category = "Source",
		meta = (EditCondition = "SourceMode == EVoxelLandSurfaceSourceMode::UnrealMaterial", EditConditionHides))
	FVoxelLandSurfaceMaterialRecipe MaterialRecipe;

	UPROPERTY(VisibleAnywhere, Category = "Bake",
		meta = (EditCondition = "SourceMode == EVoxelLandSurfaceSourceMode::UnrealMaterial", EditConditionHides))
	FVoxelLandSurfaceGeneratedBake GeneratedSurface;

	UPROPERTY(EditAnywhere, Category = "Textures",
		meta = (EditCondition = "SourceMode == EVoxelLandSurfaceSourceMode::Textures", EditConditionHides,
			ToolTip = "Tileable sRGB albedo."))
	TObjectPtr<UTexture2D> BaseColor;

	UPROPERTY(EditAnywhere, Category = "Textures",
		meta = (EditCondition = "SourceMode == EVoxelLandSurfaceSourceMode::Textures", EditConditionHides,
			ToolTip = "Tileable linear tangent-space normal."))
	TObjectPtr<UTexture2D> Normal;

	UPROPERTY(EditAnywhere, Category = "Textures",
		meta = (EditCondition = "SourceMode == EVoxelLandSurfaceSourceMode::Textures", EditConditionHides,
			ToolTip = "Linear packed channels: occlusion, roughness, metallic, and blend height in alpha."))
	TObjectPtr<UTexture2D> ORMH;

	UPROPERTY(EditAnywhere, Category = "Textures",
		meta = (ToolTip =
					"Confirm that an entirely opaque alpha channel intentionally represents a constant full blend height."))
	bool bAllowOpaqueBlendHeight = false;

	UPROPERTY(EditAnywhere, Category = "Appearance", meta = (Units = "cm", ClampMin = "1.0", ClampMax = "1000000.0"))
	double TilePeriodCm = 512.0;

	UPROPERTY(EditAnywhere, Category = "Appearance")
	FLinearColor Tint = FLinearColor::White;

	UPROPERTY(EditAnywhere, Category = "Appearance", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HeightBlendContrast = 0.25f;
#endif

#if WITH_EDITOR
	[[nodiscard]] bool ResolveSourceTextures(
		FVoxelLandSurfaceSourceTextures& Out, FText& Error, bool bRequireCurrent = true) const;
	[[nodiscard]] bool ResolveBakeSpec(FVoxelLandSurfaceBakeSpec& Out, FText& Error) const;
	[[nodiscard]] bool CaptureMaterialFingerprint(
		const FVoxelLandSurfaceBakeSpec& Spec, FGuid& Out, FText& Error) const;
	[[nodiscard]] bool IsGeneratedSurfaceCurrent(FText& Error) const;
	[[nodiscard]] static FGuid GetOutputFingerprint(const FVoxelLandSurfaceSourceTextures& Textures);
#endif

protected:
	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#endif
};
