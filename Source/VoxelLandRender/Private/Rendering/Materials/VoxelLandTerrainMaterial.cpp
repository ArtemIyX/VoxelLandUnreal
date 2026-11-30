#include "Rendering/Materials/VoxelLandTerrainMaterial.h"

#include "Data/Assets/Materials/VoxelLandMaterialPalette.h"
#include "Data/Meshing/VoxelLandMeshData.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHI.h"

const FName FVoxelLandTerrainMaterial::BaseColorParameter(TEXT("TerrainBaseColor"));
const FName FVoxelLandTerrainMaterial::NormalParameter(TEXT("TerrainNormal"));
const FName FVoxelLandTerrainMaterial::ORMHParameter(TEXT("TerrainORMH"));
const FName FVoxelLandTerrainMaterial::SlotMetadataParameter(TEXT("TerrainSlotMetadata"));
const FName FVoxelLandTerrainMaterial::SlotCountParameter(TEXT("TerrainPaletteSlotCount"));
const FName FVoxelLandTerrainMaterial::SingleSurfaceSlotParameter(TEXT("TerrainSingleSurfaceSlot"));
const FName FVoxelLandTerrainMaterial::LogicalOriginHighParameter(TEXT("TerrainLogicalOriginHigh"));
const FName FVoxelLandTerrainMaterial::LogicalOriginLowParameter(TEXT("TerrainLogicalOriginLow"));
const FName FVoxelLandTerrainMaterial::FarDistanceParameter(TEXT("TerrainFarDistanceCm"));
const FName FVoxelLandTerrainMaterial::DebugModeParameter(TEXT("TerrainDebugMode"));
const FName FVoxelLandTerrainMaterial::AmbientOcclusionStrengthParameter(TEXT("TerrainAmbientOcclusionStrength"));

static TAutoConsoleVariable<int32> CVarVoxelLandSingleSurface(TEXT("voxel.Material.SingleSurface"), 1,
	TEXT("Use the indexed single-surface shader for eligible draws. Read when terrain materials are resolved."));

static UMaterialInstanceDynamic* CreateTerrainInstance(
	UObject* Outer, UMaterialInterface* Master, const UVoxelLandMaterialPalette& Palette)
{
	UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Master, Outer);
	if (Instance)
	{
		Instance->SetTextureParameterValue(FVoxelLandTerrainMaterial::BaseColorParameter, Palette.BaseColorArray);
		Instance->SetTextureParameterValue(FVoxelLandTerrainMaterial::NormalParameter, Palette.NormalArray);
		Instance->SetTextureParameterValue(FVoxelLandTerrainMaterial::ORMHParameter, Palette.ORMHArray);
		if (Palette.BakeVersion == UVoxelLandMaterialPalette::CurrentBakeVersion)
		{
			Instance->SetTextureParameterValue(FVoxelLandTerrainMaterial::SlotMetadataParameter, Palette.SlotMetadata);
			Instance->SetScalarParameterValue(FVoxelLandTerrainMaterial::SlotCountParameter, Palette.BakedSlots.Num());
		}
	}
	return Instance;
}

UMaterialInstanceDynamic* FVoxelLandTerrainMaterial::CreateInstance(
	UObject* Outer, const UVoxelLandMaterialPalette& Palette, FString* OutIssue)
{
	if (OutIssue)
	{
		OutIssue->Reset();
	}
	if (!IsValid(Outer) || !IsValid(Palette.MasterMaterial) || !IsValid(Palette.BaseColorArray)
		|| !IsValid(Palette.NormalArray) || !IsValid(Palette.ORMHArray) || Palette.BakedSlots.IsEmpty())
	{
		return nullptr;
	}

	const bool bUsesIndexedMetadata = Palette.BakeVersion == UVoxelLandMaterialPalette::CurrentBakeVersion;
	if ((bUsesIndexedMetadata
			&& (!IsValid(Palette.SlotMetadata) || Palette.BakedSlots.Num() > UVoxelLandMaterialPalette::MaxSlots))
		|| (!bUsesIndexedMetadata && Palette.BakedSlots.Num() > FVoxelLandMaterialPaletteLimits::LegacySlots))
	{
		return nullptr;
	}

	if (bUsesIndexedMetadata && GIsRHIInitialized && !GUsingNullRHI)
	{
		if (GetMaxTextureSamplers() < 3
			|| !UE::PixelFormat::HasCapabilities(
				PF_A32B32G32R32F, EPixelFormatCapabilities::Texture2D | EPixelFormatCapabilities::TextureLoad))
		{
			if (OutIssue)
			{
				*OutIssue = TEXT(
					"Indexed palettes require three array samplers and RGBA32F texture loads from the active renderer.");
			}
			return nullptr;
		}
		const uint32 MaxExtent = GetMax2DTextureDimension();
		const uint32 MaxSlices = GetMaxTextureArrayLayers();
		for (const UTexture2DArray* Array :
			{Palette.BaseColorArray.Get(), Palette.NormalArray.Get(), Palette.ORMHArray.Get()})
		{
			if (static_cast<uint32>(Array->GetArraySize()) > MaxSlices
				|| static_cast<uint32>(Array->GetSizeX()) > MaxExtent
				|| static_cast<uint32>(Array->GetSizeY()) > MaxExtent)
			{
				if (OutIssue)
				{
					*OutIssue = FString::Printf(
						TEXT(
							"%s needs a %d x %d array with %d slices. The active renderer supports %u pixels per axis and %u slices."),
						*Array->GetName(), Array->GetSizeX(), Array->GetSizeY(), Array->GetArraySize(), MaxExtent,
						MaxSlices);
				}
				return nullptr;
			}
		}
	}

	UMaterialInstanceDynamic* Instance = CreateTerrainInstance(Outer, Palette.MasterMaterial, Palette);
	if (!Instance || bUsesIndexedMetadata)
	{
		return Instance;
	}
	for (int32 Slot = 0; Slot < Palette.BakedSlots.Num(); ++Slot)
	{
		Instance->SetVectorParameterValue(SlotTintContrastParameter(Slot), SlotTintContrast(Palette, Slot));
	}
	const int32 GroupCount = FMath::DivideAndRoundUp(Palette.BakedSlots.Num(), PeriodsPerParameter);
	for (int32 Group = 0; Group < GroupCount; ++Group)
	{
		Instance->SetVectorParameterValue(PeriodGroupParameter(Group), PeriodGroup(Palette, Group));
	}
	return Instance;
}

UMaterialInstanceDynamic* FVoxelLandTerrainMaterial::CreateSingleSurfaceInstance(
	UObject* Outer, const UVoxelLandMaterialPalette& Palette)
{
	if (CVarVoxelLandSingleSurface.GetValueOnGameThread() == 0 || !IsValid(Outer) || !Palette.HasSingleSurfaceBake())
	{
		return nullptr;
	}
	return CreateTerrainInstance(Outer, Palette.SingleSurfaceMaster, Palette);
}

static int32 FindFullWeightSlot(const FVoxelLandMaterialBlend& Blend)
{
	int32 Slot = INDEX_NONE;
	for (int32 Layer = 0; Layer < FVoxelLandMaterialBlend::LayerCount; ++Layer)
	{
		if (Blend.Weights[Layer] == 0)
		{
			continue;
		}
		if (Blend.Weights[Layer] != FVoxelLandMaterialBlend::WeightSum || Slot != INDEX_NONE)
		{
			return INDEX_NONE;
		}
		Slot = Blend.Slots[Layer];
	}
	return Slot;
}

int32 FVoxelLandTerrainMaterial::FindSingleSurfaceSlot(const FVoxelLandMeshData& Mesh)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_ResolveSingleSurfaceDraw);
	if (Mesh.Indices.IsEmpty() || Mesh.MaterialBlend.IsEmpty() || Mesh.MaterialBlend.Num() != Mesh.Vertices.Num())
	{
		return INDEX_NONE;
	}

	int32 Slot = INDEX_NONE;
	for (const uint32 Index : Mesh.Indices)
	{
		if (Index >= static_cast<uint32>(Mesh.MaterialBlend.Num()))
		{
			return INDEX_NONE;
		}
		const int32 VertexSlot = FindFullWeightSlot(Mesh.MaterialBlend[Index]);
		if (VertexSlot == INDEX_NONE || (Slot != INDEX_NONE && Slot != VertexSlot))
		{
			return INDEX_NONE;
		}
		Slot = VertexSlot;
	}
	return Slot;
}

void FVoxelLandTerrainMaterial::SetLogicalOrigin(UPrimitiveComponent& Component, const FVector3d& LogicalOrigin)
{
	const FVector3f High(LogicalOrigin);
	const FVector3f Low(LogicalOrigin - FVector3d(High));
	Component.SetCustomPrimitiveDataVector4f(LogicalOriginHighIndex, FVector4f(High, 0.0f));
	Component.SetCustomPrimitiveDataVector4f(LogicalOriginLowIndex, FVector4f(Low, 0.0f));
}

FName FVoxelLandTerrainMaterial::SlotTintContrastParameter(int32 Slot)
{
	return FName(TEXT("TerrainSlotTintContrast"), Slot + 1);
}

FName FVoxelLandTerrainMaterial::PeriodGroupParameter(int32 Group)
{
	return FName(TEXT("TerrainSlotPeriods"), Group + 1);
}

FLinearColor FVoxelLandTerrainMaterial::SlotTintContrast(const UVoxelLandMaterialPalette& Palette, int32 Slot)
{
	check(!Palette.BakedSlots.IsEmpty());
	const FVoxelLandMaterialPaletteSlot& Entry = Palette.BakedSlots[Palette.BakedSlots.IsValidIndex(Slot) ? Slot : 0];
	return FLinearColor(Entry.Tint.R, Entry.Tint.G, Entry.Tint.B, Entry.HeightBlendContrast);
}

FLinearColor FVoxelLandTerrainMaterial::PeriodGroup(const UVoxelLandMaterialPalette& Palette, int32 Group)
{
	check(!Palette.BakedSlots.IsEmpty());
	FLinearColor Periods;
	for (int32 Channel = 0; Channel < PeriodsPerParameter; ++Channel)
	{
		const int32 Slot = Group * PeriodsPerParameter + Channel;
		const FVoxelLandMaterialPaletteSlot& Entry =
			Palette.BakedSlots[Palette.BakedSlots.IsValidIndex(Slot) ? Slot : 0];
		Periods.Component(Channel) = static_cast<float>(Entry.TilePeriodCm);
	}
	return Periods;
}
