#pragma once

#include "CoreMinimal.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
struct FVoxelLandDistantTileRenderData;

class VOXELLANDRENDER_API FVoxelLandDistantTerrainMaterial final
{
public:
	static const TCHAR* const MasterPackage;
	static const TCHAR* const MasterPath;
	static const FName HeightPage;
	static const FName MacroColorPage;
	static const FName StitchPage;
	static const FName StitchFractionPage;
	static const FName HasStitchFraction;
	static const FName GridExtent;
	static const FName AxisMapping;
	static const FName HeightUv;
	static const FName MacroUv;
	static const FName HeightDecode;
	static const FName NormalStep;
	static const FName MacroTint;
	static const FName HasMacroColor;

	[[nodiscard]] static bool SupportsMaster(const UMaterialInterface& Master);
	[[nodiscard]] static UMaterialInstanceDynamic* CreateInstance(
		UObject& Outer, UMaterialInterface& Master, const FVoxelLandDistantTileRenderData& Data);
};
