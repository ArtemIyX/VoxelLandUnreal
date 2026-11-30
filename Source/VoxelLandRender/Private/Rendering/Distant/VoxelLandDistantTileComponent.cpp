#include "Rendering/Distant/VoxelLandDistantTileComponent.h"

#include "Rendering/Distant/VoxelLandDistantTerrainMaterial.h"
#include "VoxelLandDistantTileProxy.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "RHI.h"

UVoxelLandDistantTileComponent::UVoxelLandDistantTileComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCanEverAffectNavigation(false);
	SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	SetGenerateOverlapEvents(false);
	CastShadow = false;
	bCastDynamicShadow = false;
	bCastStaticShadow = false;
	bAffectDistanceFieldLighting = false;
	bAffectDynamicIndirectLighting = false;
	bReceivesDecals = false;
}

bool UVoxelLandDistantTileComponent::ValidateAxis(int32 Cells, double Size, double Spacing, double First)
{
	if (!FMath::IsFinite(static_cast<float>(Size)) || Size <= UE_KINDA_SMALL_NUMBER
		|| !FMath::IsFinite(static_cast<float>(Spacing)) || !FMath::IsFinite(static_cast<float>(First)))
	{
		return false;
	}
	if (Spacing == 0.0)
	{
		return First == 0.0;
	}
	if (Cells == 1)
	{
		return Spacing > 0.0 && First >= 0.0 && First <= Size;
	}
	const double Last = Size - First - (Cells - 2) * Spacing;
	return Spacing > 0.0 && First > 0.0 && Last > 0.0 && First <= Spacing + UE_KINDA_SMALL_NUMBER
		&& Last <= Spacing + UE_KINDA_SMALL_NUMBER;
}

bool UVoxelLandDistantTileComponent::ValidateResidentPage(const UTexture2D* Page)
{
	return IsValid(Page) && Page->GetResource() && Page->NeverStream && Page->GetNumMips() == 1 && !Page->SRGB
		&& Page->AddressX == TA_Clamp && Page->AddressY == TA_Clamp;
}

bool UVoxelLandDistantTileComponent::ValidateStitch(const FVoxelLandDistantTileRenderData& Tile)
{
	if (Tile.StitchedEdges == 0)
	{
		return !Tile.StitchedHeightPage && !Tile.StitchedFractionPage;
	}
	const UTexture2D* Stitch = Tile.StitchedHeightPage;
	const int32 Width = FMath::Max(Tile.Cells.X, Tile.Cells.Y);
	constexpr int32 Rows = FVoxelLandDistantTileRenderData::StitchPageRows;
	if (!ValidateResidentPage(Stitch) || Stitch->GetPixelFormat() != PF_G16 || Stitch->GetSizeX() != Width
		|| Stitch->GetSizeY() != Rows)
	{
		return false;
	}
	const UTexture2D* Fraction = Tile.StitchedFractionPage;
	return !Fraction
		|| (ValidateResidentPage(Fraction) && Fraction->GetPixelFormat() == PF_R32_FLOAT
			&& Fraction->GetSizeX() == Width && Fraction->GetSizeY() == Rows);
}

bool UVoxelLandDistantTileComponent::ValidateHalo(const FVector2D& Distance)
{
	constexpr double Nominal = FVoxelLandDistantTileRenderData::UseNominalHaloDistance;
	return (Distance.X == Nominal || (Distance.X >= 0.0 && FMath::IsFinite(static_cast<float>(Distance.X))))
		&& (Distance.Y == Nominal || (Distance.Y >= 0.0 && FMath::IsFinite(static_cast<float>(Distance.Y))));
}

bool UVoxelLandDistantTileComponent::ValidateTile(const FVoxelLandDistantTileRenderData& Tile)
{
	using FLayout = FVoxelLandDistantTileRenderData;
	if (Tile.Cells.X < 1 || Tile.Cells.Y < 1 || Tile.Cells.X > FLayout::MaxCellsPerAxis
		|| Tile.Cells.Y > FLayout::MaxCellsPerAxis || (Tile.StitchedEdges & ~FLayout::AllEdges) != 0
		|| !ValidateAxis(Tile.Cells.X, Tile.SizeCm.X, Tile.NominalSpacingCm.X, Tile.FirstInteriorOffsetCm.X)
		|| !ValidateAxis(Tile.Cells.Y, Tile.SizeCm.Y, Tile.NominalSpacingCm.Y, Tile.FirstInteriorOffsetCm.Y)
		|| !ValidateHalo(Tile.LowHaloDistanceCm) || !ValidateHalo(Tile.HighHaloDistanceCm)
		|| Tile.HeightDecodeCm.ContainsNaN() || Tile.HeightDecodeCm.Y < 0.0
		|| !FMath::IsFinite(static_cast<float>(Tile.HeightDecodeCm.X + Tile.HeightDecodeCm.Y))
		|| !FMath::IsFinite(static_cast<float>(Tile.HeightDecodeCm.X))
		|| !FMath::IsFinite(static_cast<float>(Tile.HeightDecodeCm.Y)) || Tile.LocalHeightBoundsCm.ContainsNaN()
		|| Tile.LocalHeightBoundsCm.X > Tile.LocalHeightBoundsCm.Y)
	{
		return false;
	}
	const FIntPoint GridSize(Tile.Cells.X + 1, Tile.Cells.Y + 1);
	const FIntPoint HaloSize(GridSize.X + 2 * FLayout::PageHalo, GridSize.Y + 2 * FLayout::PageHalo);
	const UTexture2D* Height = Tile.HeightPage;
	if (!ValidateResidentPage(Height) || Height->GetPixelFormat() != PF_G16 || Height->GetSizeX() != HaloSize.X
		|| Height->GetSizeY() != HaloSize.Y)
	{
		return false;
	}
	if (const UTexture2D* Color = Tile.MacroColorPage)
	{
		if (!IsValid(Color) || !Color->GetResource() || Color->SRGB || Color->AddressX != TA_Clamp
			|| Color->AddressY != TA_Clamp)
		{
			return false;
		}
		const FIntPoint ColorSize(Color->GetSizeX(), Color->GetSizeY());
		if (ColorSize != GridSize && ColorSize != HaloSize)
		{
			return false;
		}
	}
	return ValidateStitch(Tile);
}

bool UVoxelLandDistantTileComponent::SetTile(const FVoxelLandDistantTileRenderData& Tile, UMaterialInterface& Master)
{
	check(IsInGameThread());
	if (!FApp::CanEverRender() || GUsingNullRHI || !ValidateTile(Tile))
	{
		return false;
	}
	UMaterialInstanceDynamic* Instance = FVoxelLandDistantTerrainMaterial::CreateInstance(*this, Master, Tile);
	if (!Instance)
	{
		return false;
	}
	GridCells = Tile.Cells;
	GridStitchedEdges = Tile.StitchedEdges;
	LocalHeightBounds = Tile.LocalHeightBoundsCm;
	TileMaterial = Instance;
	SetRelativeScale3D(FVector(Tile.SizeCm.X, Tile.SizeCm.Y, 1.0));
	UpdateBounds();
	MarkRenderStateDirty();
	return true;
}

void UVoxelLandDistantTileComponent::ClearTile()
{
	check(IsInGameThread());
	GridCells = FIntPoint::ZeroValue;
	GridStitchedEdges = 0;
	LocalHeightBounds = FVector2D::ZeroVector;
	TileMaterial = nullptr;
	UpdateBounds();
	MarkRenderStateDirty();
}

void UVoxelLandDistantTileComponent::SetPublicationVisibility(TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> Visibility)
{
	check(IsInGameThread());
	check(!IsRegistered());
	PublicationVisibility = MoveTemp(Visibility);
}

FPrimitiveSceneProxy* UVoxelLandDistantTileComponent::CreateSceneProxy()
{
	if (!TileMaterial || GridCells == FIntPoint::ZeroValue || !FApp::CanEverRender() || GUsingNullRHI)
	{
		return nullptr;
	}
	return new FVoxelLandDistantTileProxy(*this, GridCells, GridStitchedEdges, PublicationVisibility);
}

FBoxSphereBounds UVoxelLandDistantTileComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	if (GridCells == FIntPoint::ZeroValue)
	{
		return FBoxSphereBounds(FBox(FVector::ZeroVector, FVector::ZeroVector)).TransformBy(LocalToWorld);
	}
	constexpr double NumericalMarginCm = 1.0;
	const FBox Local(FVector(0.0, 0.0, LocalHeightBounds.X - NumericalMarginCm),
		FVector(1.0, 1.0, LocalHeightBounds.Y + NumericalMarginCm));
	return FBoxSphereBounds(Local).TransformBy(LocalToWorld);
}

UMaterialInterface* UVoxelLandDistantTileComponent::GetMaterial(int32 ElementIndex) const
{
	return ElementIndex == 0 ? TileMaterial.Get() : nullptr;
}

void UVoxelLandDistantTileComponent::SetMaterial(int32 ElementIndex, UMaterialInterface* Material)
{
	if (ElementIndex == 0 && TileMaterial != Material)
	{
		TileMaterial = Material;
		MarkRenderStateDirty();
	}
}

void UVoxelLandDistantTileComponent::GetUsedMaterials(
	TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials) const
{
	if (TileMaterial)
	{
		OutMaterials.Add(TileMaterial);
	}
}
