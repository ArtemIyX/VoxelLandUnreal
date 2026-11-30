#pragma once

#include "Components/PrimitiveComponent.h"
#include "Rendering/Distant/VoxelLandDistantTileRenderData.h"
#include "VoxelLandDistantTileComponent.generated.h"

UCLASS(NotBlueprintable)
class VOXELLANDRENDER_API UVoxelLandDistantTileComponent final : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	UVoxelLandDistantTileComponent();

	// The caller supplies an unrotated world placement, with Z scale 1.
	// This updates XY scale to SizeCm and leaves the previous tile on failure.
	[[nodiscard]] bool SetTile(const FVoxelLandDistantTileRenderData& Tile, UMaterialInterface& Master);
	void ClearTile();

	// Set before registration. A render-thread publication can switch this
	// token together with foreground visibility and coverage.
	void SetPublicationVisibility(TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> Visibility);

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual int32 GetNumMaterials() const override { return 1; }
	virtual UMaterialInterface* GetMaterial(int32 ElementIndex) const override;
	virtual void SetMaterial(int32 ElementIndex, UMaterialInterface* Material) override;
	virtual void GetUsedMaterials(
		TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials = false) const override;

private:
	static bool ValidateTile(const FVoxelLandDistantTileRenderData& Tile);
	static bool ValidateAxis(int32 Cells, double Size, double Spacing, double First);
	static bool ValidateStitch(const FVoxelLandDistantTileRenderData& Tile);
	static bool ValidateHalo(const FVector2D& Distance);
	static bool ValidateResidentPage(const UTexture2D* Page);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> TileMaterial;

	TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> PublicationVisibility;
	FIntPoint GridCells = FIntPoint::ZeroValue;
	FVector2D LocalHeightBounds = FVector2D::ZeroVector;
	uint8 GridStitchedEdges = 0;
};
