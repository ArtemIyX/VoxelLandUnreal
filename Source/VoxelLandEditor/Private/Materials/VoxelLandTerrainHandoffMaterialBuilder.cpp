#include "VoxelLandTerrainHandoffMaterialBuilder.h"

#include "Rendering/Materials/VoxelLandTerrainHandoffParameters.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"

void FVoxelLandTerrainHandoffMaterialBuilder::ConnectOpacityMask(UMaterial& Material, bool bIsForeground)
{
	const FColor Disabled = FColor::Transparent;
	UTexture2D* DefaultMask = NewObject<UTexture2D>(&Material, TEXT("HandoffDisabled"), RF_Transactional);
	DefaultMask->SRGB = false;
	DefaultMask->NeverStream = true;
	DefaultMask->Filter = TF_Nearest;
	DefaultMask->AddressX = TA_Clamp;
	DefaultMask->AddressY = TA_Clamp;
	DefaultMask->CompressionSettings = TC_VectorDisplacementmap;
	DefaultMask->MipGenSettings = TMGS_NoMipmaps;
	DefaultMask->Source.Init(1, 1, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(&Disabled));
	DefaultMask->PostEditChange();

	UMaterialExpressionTextureObjectParameter* Texture =
		NewObject<UMaterialExpressionTextureObjectParameter>(&Material);
	Texture->Material = &Material;
	Texture->ParameterName = FVoxelLandTerrainHandoffParameters::Mask;
	Texture->Texture = DefaultMask;
	Texture->SamplerType = SAMPLERTYPE_LinearColor;
	Material.GetExpressionCollection().AddExpression(Texture);

	UMaterialExpressionWorldPosition* Position = NewObject<UMaterialExpressionWorldPosition>(&Material);
	Position->Material = &Material;
	Position->WorldPositionShaderOffset = WPT_Default;
	Material.GetExpressionCollection().AddExpression(Position);

	UMaterialExpressionCustom* Opacity = NewObject<UMaterialExpressionCustom>(&Material);
	Opacity->Material = &Material;
	Opacity->Description = TEXT("VoxelLand terrain handoff");
	Opacity->OutputType = CMOT_Float1;
	Opacity->IncludeFilePaths.Add(TEXT("/Plugin/VoxelLand/Private/VoxelLandTerrainHandoff.ush"));
	Opacity->Code = FString::Printf(
		TEXT("return VoxelLandHandoffOpacity(Mask, WSToDF(LWCWorldPosition), Parameters.SvPosition.xy, %s);"),
		bIsForeground ? TEXT("true") : TEXT("false"));
	FCustomInput& MaskInput = Opacity->Inputs.AddDefaulted_GetRef();
	MaskInput.InputName = TEXT("Mask");
	MaskInput.Input.Connect(0, Texture);
	FCustomInput& PositionInput = Opacity->Inputs.AddDefaulted_GetRef();
	PositionInput.InputName = TEXT("WorldPosition");
	PositionInput.Input.Connect(0, Position);
	Material.GetExpressionCollection().AddExpression(Opacity);

	Material.BlendMode = BLEND_Masked;
	Material.OpacityMaskClipValue = 0.5f;
	Material.GetEditorOnlyData()->OpacityMask.Connect(0, Opacity);
}
