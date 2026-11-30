#include "Materials/VoxelLandDistantTerrainMaterialBuilder.h"

#include "VoxelLandTerrainHandoffMaterialBuilder.h"

#include "Rendering/Distant/VoxelLandDistantTerrainMaterial.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexInterpolator.h"
#include "UObject/Package.h"

class FVoxelLandDistantTerrainMaterialNodes final
{
public:
	template <typename TExpression> static TExpression& Add(UMaterial& Material)
	{
		TExpression* Expression = NewObject<TExpression>(&Material);
		Expression->Material = &Material;
		Material.GetExpressionCollection().AddExpression(Expression);
		return *Expression;
	}

	static UMaterialExpression& AddUV(UMaterial& Material, int32 Index)
	{
		UMaterialExpressionTextureCoordinate& UV = Add<UMaterialExpressionTextureCoordinate>(Material);
		UV.CoordinateIndex = Index;
		return UV;
	}

	static UMaterialExpression& AddVector(UMaterial& Material, FName Name, const FLinearColor& Default)
	{
		UMaterialExpressionVectorParameter& Expression = Add<UMaterialExpressionVectorParameter>(Material);
		Expression.ParameterName = Name;
		Expression.DefaultValue = Default;
		return Expression;
	}

	static UMaterialExpression& AddScalar(UMaterial& Material, FName Name)
	{
		UMaterialExpressionScalarParameter& Expression = Add<UMaterialExpressionScalarParameter>(Material);
		Expression.ParameterName = Name;
		Expression.DefaultValue = 0.f;
		return Expression;
	}

	static UMaterialExpression& AddTexture(UMaterial& Material, FName Parameter, UTexture2D& Texture)
	{
		UMaterialExpressionTextureObjectParameter& Expression =
			Add<UMaterialExpressionTextureObjectParameter>(Material);
		Expression.ParameterName = Parameter;
		Expression.Texture = &Texture;
		Expression.SamplerType = UMaterialExpressionTextureObjectParameter::GetSamplerTypeForTexture(&Texture);
		return Expression;
	}

	static UMaterialExpressionCustom& AddCustom(UMaterial& Material, const TCHAR* Label, const TCHAR* Code)
	{
		UMaterialExpressionCustom& Expression = Add<UMaterialExpressionCustom>(Material);
		Expression.OutputType = CMOT_Float3;
		Expression.Description = Label;
		Expression.Code = Code;
		Expression.IncludeFilePaths.Add(TEXT("/Plugin/VoxelLand/Private/VoxelLandDistantTerrain.ush"));
		return Expression;
	}

	static void Connect(
		UMaterialExpressionCustom& Custom, FName Input, UMaterialExpression& Expression, int32 Output = 0)
	{
		FCustomInput& Slot = Custom.Inputs.AddDefaulted_GetRef();
		Slot.InputName = Input;
		Slot.Input.Connect(Output, &Expression);
	}

	static UTexture2D& AddDefaultHeight(UMaterial& Material)
	{
		static constexpr uint16 Zero = 0;
		UTexture2D& Texture = AddDefaultTexture(Material, TEXT("FlatHeight"));
		Texture.CompressionSettings = TC_Grayscale;
		Texture.Source.Init(1, 1, 1, 1, TSF_G16, reinterpret_cast<const uint8*>(&Zero));
		Texture.PostEditChange();
		return Texture;
	}

	static UTexture2D& AddDefaultColor(UMaterial& Material)
	{
		const FColor White = FColor::White;
		UTexture2D& Texture = AddDefaultTexture(Material, TEXT("WhiteMacro"));
		Texture.CompressionSettings = TC_VectorDisplacementmap;
		Texture.Source.Init(1, 1, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(&White));
		Texture.PostEditChange();
		return Texture;
	}

	static constexpr int32 VectorRGBAOutput = 5;

private:
	static UTexture2D& AddDefaultTexture(UMaterial& Material, FName Name)
	{
		UTexture2D* Texture = NewObject<UTexture2D>(&Material, Name, RF_Transactional);
		Texture->SRGB = false;
		Texture->NeverStream = true;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->MipGenSettings = TMGS_NoMipmaps;
		Texture->Filter = TF_Bilinear;
		return *Texture;
	}
};

UMaterial* FVoxelLandDistantTerrainMaterialBuilder::CreateSharedMaster()
{
	using FParams = FVoxelLandDistantTerrainMaterial;
	if (LoadObject<UMaterial>(nullptr, FParams::MasterPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		return nullptr;
	}

	UPackage* Package = CreatePackage(FParams::MasterPackage);
	UMaterial* Material =
		NewObject<UMaterial>(Package, TEXT("M_VoxelLandDistantTerrain"), RF_Public | RF_Standalone | RF_Transactional);
	BuildExpressions(*Material);
	return Material;
}

UMaterial* FVoxelLandDistantTerrainMaterialBuilder::Build(UObject& Outer, FName Name)
{
	UMaterial* Material = NewObject<UMaterial>(&Outer, Name, RF_Transient);
	BuildExpressions(*Material);
	return Material;
}

void FVoxelLandDistantTerrainMaterialBuilder::BuildExpressions(UMaterial& Material)
{
	using FNode = FVoxelLandDistantTerrainMaterialNodes;
	using FParams = FVoxelLandDistantTerrainMaterial;
	Material.MaterialDomain = MD_Surface;
	Material.SetShadingModel(MSM_DefaultLit);
	Material.bTangentSpaceNormal = false;

	UTexture2D& DefaultHeight = FNode::AddDefaultHeight(Material);
	UTexture2D& DefaultColor = FNode::AddDefaultColor(Material);
	UMaterialExpression& Height = FNode::AddTexture(Material, FParams::HeightPage, DefaultHeight);
	UMaterialExpression& Macro = FNode::AddTexture(Material, FParams::MacroColorPage, DefaultColor);
	UMaterialExpression& Stitch = FNode::AddTexture(Material, FParams::StitchPage, DefaultHeight);
	UMaterialExpression& Fraction = FNode::AddTexture(Material, FParams::StitchFractionPage, DefaultHeight);
	UMaterialExpression& GridUV = FNode::AddUV(Material, 0);
	UMaterialExpression& StitchUV = FNode::AddUV(Material, 1);
	UMaterialExpression& HeightUV = FNode::AddVector(Material, FParams::HeightUv, FLinearColor(0, 0, .5f, .5f));
	UMaterialExpression& MacroUV = FNode::AddVector(Material, FParams::MacroUv, FLinearColor(0, 0, .5f, .5f));
	UMaterialExpression& Decode = FNode::AddVector(Material, FParams::HeightDecode, FLinearColor::Transparent);
	UMaterialExpression& NormalStep = FNode::AddVector(Material, FParams::NormalStep, FLinearColor::Transparent);
	UMaterialExpression& Tint = FNode::AddVector(Material, FParams::MacroTint, FLinearColor::White);
	UMaterialExpression& HasMacro = FNode::AddScalar(Material, FParams::HasMacroColor);
	UMaterialExpression& HasFraction = FNode::AddScalar(Material, FParams::HasStitchFraction);
	UMaterialExpression& GridExtent = FNode::AddVector(Material, FParams::GridExtent, FLinearColor::White);
	UMaterialExpression& Axis = FNode::AddVector(Material, FParams::AxisMapping, FLinearColor::White);

	UMaterialExpressionCustom& RimUV = FNode::AddCustom(Material, TEXT("Corrected Grid UV"),
		TEXT(
			"return VoxelLandDistantVertexGridUV(Fraction, FractionSampler, GridUV, StitchUV, Extent.zw, HasFraction);"));
	RimUV.OutputType = CMOT_Float2;
	FNode::Connect(RimUV, TEXT("Fraction"), Fraction);
	FNode::Connect(RimUV, TEXT("GridUV"), GridUV);
	FNode::Connect(RimUV, TEXT("StitchUV"), StitchUV);
	FNode::Connect(RimUV, TEXT("Extent"), GridExtent, FNode::VectorRGBAOutput);
	FNode::Connect(RimUV, TEXT("HasFraction"), HasFraction);
	UMaterialExpressionVertexInterpolator& PixelUV = FNode::Add<UMaterialExpressionVertexInterpolator>(Material);
	PixelUV.Input.Connect(0, &RimUV);

	UMaterialExpressionCustom& Wpo = FNode::AddCustom(Material, TEXT("Distant Height"),
		TEXT("return VoxelLandDistantDisplacement(Height, HeightSampler, Stitch, StitchSampler,"
			 " GridUV, StitchUV, CorrectedUV, HeightUV, Decode.xy, Extent, Axis);"));
	FNode::Connect(Wpo, TEXT("Height"), Height);
	FNode::Connect(Wpo, TEXT("Stitch"), Stitch);
	FNode::Connect(Wpo, TEXT("CorrectedUV"), RimUV);
	FNode::Connect(Wpo, TEXT("Extent"), GridExtent, FNode::VectorRGBAOutput);
	FNode::Connect(Wpo, TEXT("Axis"), Axis, FNode::VectorRGBAOutput);
	FNode::Connect(Wpo, TEXT("GridUV"), GridUV);
	FNode::Connect(Wpo, TEXT("StitchUV"), StitchUV);
	FNode::Connect(Wpo, TEXT("HeightUV"), HeightUV, FNode::VectorRGBAOutput);
	FNode::Connect(Wpo, TEXT("Decode"), Decode);

	UMaterialExpressionCustom& Normal = FNode::AddCustom(Material, TEXT("Halo Normal"),
		TEXT("return VoxelLandDistantNormal(Height, HeightSampler, GridUV, HeightUV, NormalStep.xy, Decode.y,"
			 " Extent, Axis, float4(NormalStep.zw, Decode.zw));"));
	FNode::Connect(Normal, TEXT("Height"), Height);
	FNode::Connect(Normal, TEXT("GridUV"), PixelUV);
	FNode::Connect(Normal, TEXT("HeightUV"), HeightUV, FNode::VectorRGBAOutput);
	FNode::Connect(Normal, TEXT("NormalStep"), NormalStep, FNode::VectorRGBAOutput);
	FNode::Connect(Normal, TEXT("Decode"), Decode, FNode::VectorRGBAOutput);
	FNode::Connect(Normal, TEXT("Extent"), GridExtent, FNode::VectorRGBAOutput);
	FNode::Connect(Normal, TEXT("Axis"), Axis, FNode::VectorRGBAOutput);

	UMaterialExpressionCustom& Color = FNode::AddCustom(Material, TEXT("Macro Color"),
		TEXT("return VoxelLandDistantColor(Macro, MacroSampler, GridUV, MacroUV, Tint.rgb, HasMacro);"));
	FNode::Connect(Color, TEXT("Macro"), Macro);
	FNode::Connect(Color, TEXT("GridUV"), PixelUV);
	FNode::Connect(Color, TEXT("MacroUV"), MacroUV, FNode::VectorRGBAOutput);
	FNode::Connect(Color, TEXT("Tint"), Tint);
	FNode::Connect(Color, TEXT("HasMacro"), HasMacro);

	UMaterialEditorOnlyData& Outputs = *Material.GetEditorOnlyData();
	Outputs.WorldPositionOffset.Connect(0, &Wpo);
	Outputs.Normal.Connect(0, &Normal);
	Outputs.BaseColor.Connect(0, &Color);
	Outputs.Roughness.UseConstant = true;
	Outputs.Roughness.Constant = 0.9f;
	FVoxelLandTerrainHandoffMaterialBuilder::ConnectOpacityMask(Material, false);
	Material.PostEditChange();
}
