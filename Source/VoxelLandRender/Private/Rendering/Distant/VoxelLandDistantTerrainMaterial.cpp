#include "Rendering/Distant/VoxelLandDistantTerrainMaterial.h"

#include "Rendering/Distant/VoxelLandDistantTileRenderData.h"
#include "Rendering/Materials/VoxelLandTerrainHandoffParameters.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"

const TCHAR* const FVoxelLandDistantTerrainMaterial::MasterPackage =
	TEXT("/VoxelLand/Materials/M_VoxelLandDistantTerrain");
const TCHAR* const FVoxelLandDistantTerrainMaterial::MasterPath =
	TEXT("/VoxelLand/Materials/M_VoxelLandDistantTerrain.M_VoxelLandDistantTerrain");

const FName FVoxelLandDistantTerrainMaterial::HeightPage(TEXT("HorizonHeightPage"));
const FName FVoxelLandDistantTerrainMaterial::MacroColorPage(TEXT("HorizonMacroColorPage"));
const FName FVoxelLandDistantTerrainMaterial::StitchPage(TEXT("HorizonStitchHeightPage"));
const FName FVoxelLandDistantTerrainMaterial::StitchFractionPage(TEXT("HorizonStitchFractionPage"));
const FName FVoxelLandDistantTerrainMaterial::HasStitchFraction(TEXT("HorizonHasStitchFraction"));
const FName FVoxelLandDistantTerrainMaterial::GridExtent(TEXT("HorizonGridExtent"));
const FName FVoxelLandDistantTerrainMaterial::AxisMapping(TEXT("HorizonAxisMapping"));
const FName FVoxelLandDistantTerrainMaterial::HeightUv(TEXT("HorizonHeightUv"));
const FName FVoxelLandDistantTerrainMaterial::MacroUv(TEXT("HorizonMacroUv"));
const FName FVoxelLandDistantTerrainMaterial::HeightDecode(TEXT("HorizonHeightDecode"));
const FName FVoxelLandDistantTerrainMaterial::NormalStep(TEXT("HorizonNormalStep"));
const FName FVoxelLandDistantTerrainMaterial::MacroTint(TEXT("HorizonMacroTint"));
const FName FVoxelLandDistantTerrainMaterial::HasMacroColor(TEXT("HorizonHasMacroColor"));

bool FVoxelLandDistantTerrainMaterial::SupportsMaster(const UMaterialInterface& Master)
{
	const UMaterial* Material = Master.GetMaterial();
	UTexture* Texture = nullptr;
	return Material && Material->MaterialDomain == MD_Surface && Master.GetBlendMode() == BLEND_Masked
		&& Master.GetTextureParameterValue(FMaterialParameterInfo(HeightPage), Texture)
		&& Master.GetTextureParameterValue(FMaterialParameterInfo(FVoxelLandTerrainHandoffParameters::Mask), Texture);
}

UMaterialInstanceDynamic* FVoxelLandDistantTerrainMaterial::CreateInstance(
	UObject& Outer, UMaterialInterface& Master, const FVoxelLandDistantTileRenderData& Data)
{
	if (!SupportsMaster(Master) || !Data.HeightPage)
	{
		return nullptr;
	}

	UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(&Master, &Outer);
	if (!Instance)
	{
		return nullptr;
	}
	const float InvWidth = 1.0f / Data.HeightPage->GetSizeX();
	const float InvHeight = 1.0f / Data.HeightPage->GetSizeY();
	constexpr float FirstCenter = FVoxelLandDistantTileRenderData::PageHalo + 0.5f;
	Instance->SetTextureParameterValue(HeightPage, Data.HeightPage);
	Instance->SetVectorParameterValue(HeightUv, FLinearColor(Data.Cells.X * InvWidth, Data.Cells.Y * InvHeight,
													FirstCenter * InvWidth, FirstCenter * InvHeight));
	const double StepX = Data.NominalSpacingCm.X > 0.0 ? Data.NominalSpacingCm.X : Data.SizeCm.X / Data.Cells.X;
	const double StepY = Data.NominalSpacingCm.Y > 0.0 ? Data.NominalSpacingCm.Y : Data.SizeCm.Y / Data.Cells.Y;
	const double LowX = Data.LowHaloDistanceCm.X >= 0.0 ? Data.LowHaloDistanceCm.X : StepX;
	const double LowY = Data.LowHaloDistanceCm.Y >= 0.0 ? Data.LowHaloDistanceCm.Y : StepY;
	const double HighX = Data.HighHaloDistanceCm.X >= 0.0 ? Data.HighHaloDistanceCm.X : StepX;
	const double HighY = Data.HighHaloDistanceCm.Y >= 0.0 ? Data.HighHaloDistanceCm.Y : StepY;
	Instance->SetVectorParameterValue(
		HeightDecode, FLinearColor(static_cast<float>(Data.HeightDecodeCm.X), static_cast<float>(Data.HeightDecodeCm.Y),
						  static_cast<float>(HighX), static_cast<float>(HighY)));
	Instance->SetVectorParameterValue(
		NormalStep, FLinearColor(InvWidth, InvHeight, static_cast<float>(LowX), static_cast<float>(LowY)));
	const double FirstX = Data.FirstInteriorOffsetCm.X > 0.0 ? Data.FirstInteriorOffsetCm.X : StepX;
	const double FirstY = Data.FirstInteriorOffsetCm.Y > 0.0 ? Data.FirstInteriorOffsetCm.Y : StepY;
	Instance->SetVectorParameterValue(GridExtent,
		FLinearColor(static_cast<float>(Data.SizeCm.X), static_cast<float>(Data.SizeCm.Y), Data.Cells.X, Data.Cells.Y));
	Instance->SetVectorParameterValue(AxisMapping, FLinearColor(static_cast<float>(StepX), static_cast<float>(StepY),
													   static_cast<float>(FirstX), static_cast<float>(FirstY)));
	Instance->SetVectorParameterValue(MacroTint, Data.MacroTint);
	if (Data.MacroColorPage)
	{
		Instance->SetTextureParameterValue(MacroColorPage, Data.MacroColorPage);
		const float MacroInvWidth = 1.0f / Data.MacroColorPage->GetSizeX();
		const float MacroInvHeight = 1.0f / Data.MacroColorPage->GetSizeY();
		const int32 MacroHalo = Data.MacroColorPage->GetSizeX() == Data.Cells.X + 1 ? 0 : 1;
		const float MacroFirstCenter = MacroHalo + 0.5f;
		Instance->SetVectorParameterValue(
			MacroUv, FLinearColor(Data.Cells.X * MacroInvWidth, Data.Cells.Y * MacroInvHeight,
						 MacroFirstCenter * MacroInvWidth, MacroFirstCenter * MacroInvHeight));
		Instance->SetScalarParameterValue(HasMacroColor, 1.f);
	}
	if (Data.StitchedHeightPage)
	{
		Instance->SetTextureParameterValue(StitchPage, Data.StitchedHeightPage);
	}
	if (Data.StitchedFractionPage)
	{
		Instance->SetTextureParameterValue(StitchFractionPage, Data.StitchedFractionPage);
		Instance->SetScalarParameterValue(HasStitchFraction, 1.f);
	}
	return Instance;
}
