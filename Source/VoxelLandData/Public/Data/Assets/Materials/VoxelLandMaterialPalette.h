#pragma once

#include "CoreMinimal.h"
#include "Data/Assets/Materials/VoxelLandMaterialPaletteLimits.h"
#include "Data/Assets/Materials/VoxelLandMaterialPaletteSlot.h"
#include "Engine/DataAsset.h"
#include "VoxelLandMaterialPalette.generated.h"

class FVoxelLandMaterialPaletteBaker;
class UMaterialInterface;
class UTexture2D;
class UTexture2DArray;
class UVoxelLandSurfaceMaterial;

UCLASS(BlueprintType, HideDropdown, meta = (DisplayName = "Material Palette"))
class VOXELLANDDATA_API UVoxelLandMaterialPalette final : public UDataAsset
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxSlots = FVoxelLandMaterialPaletteLimits::MaxSlots;
	static constexpr int32 LegacyBakeVersion = 1;
	static constexpr int32 CurrentBakeVersion = 2;
	static constexpr int32 CurrentSingleSurfaceVersion = 1;
	static constexpr int32 CurrentDerivedAppearanceVersion = 1;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	int32 DerivedAppearanceVersion = 0;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Palette",
		meta = (ToolTip = "Slot 0 is the fallback. List order determines baked texture slices."))
	TArray<TObjectPtr<UVoxelLandSurfaceMaterial>> Surfaces;
#endif

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	int32 BakeVersion = 0;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FGuid LayoutIdentity;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	FGuid ShadingIdentity;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TArray<FVoxelLandMaterialPaletteSlot> BakedSlots;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UTexture2DArray> BaseColorArray;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UTexture2DArray> NormalArray;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UTexture2DArray> ORMHArray;

	// RGBA32F, 128 columns and two rows. Row zero is tint RGB plus contrast; row one R is period in centimeters.
	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UTexture2D> SlotMetadata;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UMaterialInterface> MasterMaterial;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	int32 SingleSurfaceVersion = 0;

	UPROPERTY(VisibleAnywhere, Category = "Bake")
	TObjectPtr<UMaterialInterface> SingleSurfaceMaster;

	[[nodiscard]] bool HasSingleSurfaceBake() const;

	[[nodiscard]] bool ValidateBake(FText& OutError) const;
	[[nodiscard]] static FGuid MakeLayoutIdentity(TConstArrayView<FVoxelLandMaterialPaletteSlot> Slots);

#if WITH_EDITOR
	[[nodiscard]] bool IsBakeStale(bool bRequireCurrentSurfaces = true) const;
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

private:
	friend class FVoxelLandMaterialPaletteBaker;

#if WITH_EDITOR
	[[nodiscard]] bool CaptureSourceFingerprints(
		TArray<FGuid>& OutFingerprints, bool bRequireCurrentSurfaces = true) const;
#endif

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TArray<FGuid> SourceFingerprints;
#endif
};
