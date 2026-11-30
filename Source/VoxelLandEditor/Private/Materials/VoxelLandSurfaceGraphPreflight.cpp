#include "Materials/VoxelLandSurfaceGraphPreflight.h"
#include "Engine/Texture2D.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialAttributeDefinitionMap.h"
#include "Materials/MaterialExpressionCustomOutput.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionMakeMaterialAttributes.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter.h"
#include "Materials/MaterialExpressionVectorNoise.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"

#define LOCTEXT_NAMESPACE "VoxelLandSurfaceGraph"

class FVoxelLandSurfaceGraphWalk final
{
public:
	explicit FVoxelLandSurfaceGraphWalk(UMaterialInterface& InEffective, FText& InError)
		: Effective(InEffective)
		, Error(InError)
	{
	}

	[[nodiscard]] bool Run(EVoxelLandSurfaceCaptureChannels& Out)
	{
		UMaterial* Base = ResolveBaseMaterial();
		if (!Base)
		{
			return Fail(TEXT("Material"), nullptr,
				LOCTEXT("ParentChain",
					"Use a material asset or a saved material instance with a resolved, acyclic parent chain."));
		}
		const FMaterialShadingModelField Shading = Effective.GetShadingModels();
		if (Base->MaterialDomain != MD_Surface || Effective.GetBlendMode() != BLEND_Opaque
			|| !Shading.HasOnlyShadingModel(MSM_DefaultLit) || !Base->bTangentSpaceNormal)
		{
			return Fail(TEXT("Material"), nullptr,
				LOCTEXT("MaterialSettings", "Use an opaque Default Lit Surface material with tangent-space normals."));
		}
		TArray<UMaterialExpressionCustomOutput*> CustomOutputs;
		Base->GetAllCustomOutputExpressions(CustomOutputs);
		if (!CustomOutputs.IsEmpty())
		{
			return Fail(TEXT("Custom Output"), CustomOutputs[0],
				LOCTEXT("CustomOutput", "Custom material outputs have no tile representation."));
		}

		if (Base->bUseMaterialAttributes)
		{
			return WalkAttributes(*Base, Out);
		}
		return WalkMaterialProperties(*Base, Out);
	}

private:
	static constexpr int32 MaxParentDepth = 32;
	static constexpr int32 MaxGraphVisits = 4096;
	static constexpr int32 MaxGraphDepth = 64;

	[[nodiscard]] UMaterial* ResolveBaseMaterial() const
	{
		TSet<UMaterialInterface*> Seen;
		for (UMaterialInterface* Entry = &Effective; IsValid(Entry) && Seen.Num() < MaxParentDepth;)
		{
			if (Seen.Contains(Entry))
			{
				return nullptr;
			}
			Seen.Add(Entry);
			if (UMaterial* Base = Cast<UMaterial>(Entry))
			{
				return Base;
			}
			const UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Entry);
			if (!Instance || !Instance->IsAsset())
			{
				return nullptr;
			}
			Entry = Instance->Parent;
		}
		return nullptr;
	}

	[[nodiscard]] static EVoxelLandSurfaceCaptureChannels CaptureChannel(EMaterialProperty MaterialProperty)
	{
		switch (MaterialProperty)
		{
			case MP_BaseColor:
				return EVoxelLandSurfaceCaptureChannels::BaseColor;
			case MP_Normal:
				return EVoxelLandSurfaceCaptureChannels::Normal;
			case MP_AmbientOcclusion:
				return EVoxelLandSurfaceCaptureChannels::Occlusion;
			case MP_Roughness:
				return EVoxelLandSurfaceCaptureChannels::Roughness;
			case MP_Metallic:
				return EVoxelLandSurfaceCaptureChannels::Metallic;
			default:
				return EVoxelLandSurfaceCaptureChannels::None;
		}
	}

	[[nodiscard]] bool WalkMaterialProperties(UMaterial& Base, EVoxelLandSurfaceCaptureChannels& Out)
	{
		for (int32 Index = 0; Index < MP_MAX; ++Index)
		{
			const EMaterialProperty MaterialProperty = static_cast<EMaterialProperty>(Index);
			FMaterialInputDescription Description;
			if (!Base.GetExpressionInputDescription(MaterialProperty, Description) || !Description.Input
				|| (!Description.Input->Expression && !Description.bUseConstant)
				|| MaterialProperty == MP_MaterialAttributes)
			{
				continue;
			}
			const FString& Label = FMaterialAttributeDefinitionMap::GetAttributeName(MaterialProperty);
			if (!WalkProperty(*Description.Input, CaptureChannel(MaterialProperty), *Label, Out))
			{
				return false;
			}
		}
		return true;
	}

	[[nodiscard]] bool WalkAttributes(UMaterial& Base, EVoxelLandSurfaceCaptureChannels& Out)
	{
		const FExpressionInput* Root = Base.GetExpressionInputForProperty(MP_MaterialAttributes);
		const UMaterialExpressionMakeMaterialAttributes* Attributes =
			Root ? Cast<UMaterialExpressionMakeMaterialAttributes>(Root->Expression) : nullptr;
		if (!Attributes || Root->OutputIndex != 0)
		{
			return Fail(TEXT("Material Attributes"), Root ? Root->Expression : nullptr,
				LOCTEXT("Attributes",
					"Connect a single Make Material Attributes node so all active outputs can be validated."));
		}
		for (int32 Index = 0; const FExpressionInput* Input = Attributes->GetInput(Index); ++Index)
		{
			if (!Input->Expression)
			{
				continue;
			}
			EVoxelLandSurfaceCaptureChannels Channel = EVoxelLandSurfaceCaptureChannels::None;
			if (Input == &Attributes->BaseColor)
			{
				Channel = EVoxelLandSurfaceCaptureChannels::BaseColor;
			}
			else if (Input == &Attributes->Normal)
			{
				Channel = EVoxelLandSurfaceCaptureChannels::Normal;
			}
			else if (Input == &Attributes->AmbientOcclusion)
			{
				Channel = EVoxelLandSurfaceCaptureChannels::Occlusion;
			}
			else if (Input == &Attributes->Roughness)
			{
				Channel = EVoxelLandSurfaceCaptureChannels::Roughness;
			}
			else if (Input == &Attributes->Metallic)
			{
				Channel = EVoxelLandSurfaceCaptureChannels::Metallic;
			}
			const FString Label = Attributes->GetInputName(Index).ToString();
			if (!WalkProperty(*Input, Channel, *Label, Out))
			{
				return false;
			}
		}
		const FExpressionInput* CustomUV = Base.GetExpressionInputForProperty(MP_CustomizedUVs0);
		return !CustomUV || !CustomUV->Expression
			|| Fail(TEXT("Customized UV0"), CustomUV->Expression,
				LOCTEXT("CustomUV", "Use UV0 directly; an authored Customized UV0 cannot be baked by this profile."));
	}

	[[nodiscard]] bool WalkProperty(const FExpressionInput& Input, EVoxelLandSurfaceCaptureChannels Channel,
		const TCHAR* Label, EVoxelLandSurfaceCaptureChannels& Out)
	{
		PropertyLabel = Label;
		if (Channel == EVoxelLandSurfaceCaptureChannels::None)
		{
			return Fail(Label, Input.Expression,
				LOCTEXT("UnsupportedOutput", "This connected material output has no terrain channel."));
		}
		if (!Walk(Input, nullptr, 0))
		{
			return false;
		}
		Out |= Channel;
		return true;
	}

	struct FFunctionContext
	{
		const UMaterialExpressionMaterialFunctionCall& Call;
		const FFunctionContext* Parent = nullptr;
	};

	[[nodiscard]] bool Walk(const FExpressionInput& Input, const FFunctionContext* Context, int32 Depth)
	{
		const UMaterialExpression* Expression = Input.Expression;
		if (!Expression)
		{
			return true;
		}
		const FActiveExpression Entry(Expression, Context);
		if (++Visits > MaxGraphVisits || Depth >= MaxGraphDepth || Active.Contains(Entry))
		{
			return Reject(*Expression,
				LOCTEXT("GraphBounds", "The reachable graph has a cycle or exceeds the bake traversal budget."));
		}
		Active.Add(Entry);
		const bool bIsSupported = WalkExpression(*Expression, Input.OutputIndex, Context, Depth + 1);
		Active.Pop(EAllowShrinking::No);
		return bIsSupported;
	}

	[[nodiscard]] bool WalkExpression(
		const UMaterialExpression& Expression, int32 OutputIndex, const FFunctionContext* Context, int32 Depth)
	{
		if (const UMaterialExpressionStaticSwitchParameter* Switch =
				Cast<UMaterialExpressionStaticSwitchParameter>(&Expression))
		{
			if (Context || Switch->ParameterName.IsNone())
			{
				return Reject(
					Expression, LOCTEXT("AmbiguousSwitch", "Use a named global static switch at the material root."));
			}
			const bool* PriorDefault = SwitchDefaults.Find(Switch->ParameterName);
			if (PriorDefault && *PriorDefault != Switch->DefaultValue)
			{
				return Reject(Expression, LOCTEXT("ConflictingSwitches",
											  "Repeated static switches must have unambiguous matching defaults."));
			}
			SwitchDefaults.Add(Switch->ParameterName, Switch->DefaultValue);
			bool bUseA = Switch->DefaultValue;
			FGuid ExpressionGuid;
			if (!Effective.GetStaticSwitchParameterValue(
					FHashedMaterialParameterInfo(Switch->ParameterName), bUseA, ExpressionGuid))
			{
				bUseA = Switch->DefaultValue;
			}
			const FExpressionInput& Branch = bUseA ? Switch->A : Switch->B;
			return Branch.Expression
					 ? Walk(Branch, Context, Depth)
					 : Reject(Expression, LOCTEXT("MissingSwitchBranch", "Connect the selected static switch branch."));
		}
		if (const UMaterialExpressionMaterialFunctionCall* Call =
				Cast<UMaterialExpressionMaterialFunctionCall>(&Expression))
		{
			if (!Cast<UMaterialFunction>(Call->MaterialFunction) || OutputIndex != 0 || Call->FunctionOutputs.Num() != 1
				|| !Call->FunctionOutputs[0].ExpressionOutput
				|| !Call->FunctionOutputs[0].ExpressionOutput->A.Expression)
			{
				return Reject(Expression, LOCTEXT("UnsupportedFunction",
											  "Use a resolved plain material function with one connected output."));
			}
			for (const FFunctionContext* Ancestor = Context; Ancestor; Ancestor = Ancestor->Parent)
			{
				if (Ancestor->Call.MaterialFunction == Call->MaterialFunction)
				{
					return Reject(
						Expression, LOCTEXT("RecursiveFunction", "Recursive material functions cannot be baked."));
				}
			}
			const FFunctionContext Next{*Call, Context};
			return Walk(Call->FunctionOutputs[0].ExpressionOutput->A, &Next, Depth);
		}
		if (const UMaterialExpressionFunctionInput* FunctionInput = Cast<UMaterialExpressionFunctionInput>(&Expression))
		{
			return WalkFunctionInput(*FunctionInput, Context, Depth);
		}
		if (const UMaterialExpressionNamedRerouteUsage* Reroute =
				Cast<UMaterialExpressionNamedRerouteUsage>(&Expression))
		{
			return Reroute->Declaration
					 ? Walk(Reroute->Declaration->Input, Context, Depth)
					 : Reject(Expression, LOCTEXT("MissingReroute", "Reconnect the named reroute declaration."));
		}
		if (!ValidateLeaf(Expression, Context))
		{
			return false;
		}
		for (int32 Index = 0; const FExpressionInput* Inner = Expression.GetInput(Index); ++Index)
		{
			if (!Walk(*Inner, Context, Depth))
			{
				return false;
			}
		}
		return true;
	}

	[[nodiscard]] bool WalkFunctionInput(
		const UMaterialExpressionFunctionInput& Input, const FFunctionContext* Context, int32 Depth)
	{
		if (Context)
		{
			for (const FFunctionExpressionInput& Binding : Context->Call.FunctionInputs)
			{
				if (Binding.ExpressionInputId == Input.Id && Binding.Input.Expression)
				{
					return Walk(Binding.Input, Context->Parent, Depth);
				}
			}
		}
		return Reject(Input, LOCTEXT("UnboundFunctionInput", "Connect this material function input at the call site."));
	}

	[[nodiscard]] bool ValidateLeaf(const UMaterialExpression& Expression, const FFunctionContext* Context)
	{
		if (const UMaterialExpressionTextureCoordinate* UV = Cast<UMaterialExpressionTextureCoordinate>(&Expression))
		{
			return UV->CoordinateIndex == 0
				|| Reject(Expression, LOCTEXT("UVIndex", "Only UV0 is available on a tile."));
		}
		if (const UMaterialExpressionNoise* Noise = Cast<UMaterialExpressionNoise>(&Expression))
		{
			return Noise->Position.Expression
				|| Reject(Expression,
					LOCTEXT("NoisePosition", "Connect a UV-based Position; the default is world position."));
		}
		if (const UMaterialExpressionVectorNoise* Noise = Cast<UMaterialExpressionVectorNoise>(&Expression))
		{
			return Noise->Position.Expression
				|| Reject(Expression,
					LOCTEXT("VectorNoisePosition", "Connect a UV-based Position; the default is world position."));
		}
		if (const UMaterialExpressionScalarParameter* Scalar = Cast<UMaterialExpressionScalarParameter>(&Expression))
		{
			return !Scalar->bUseCustomPrimitiveData
				|| Reject(Expression, LOCTEXT("PrimitiveScalar", "Primitive data is unavailable in a tile bake."));
		}
		if (const UMaterialExpressionVectorParameter* Vector = Cast<UMaterialExpressionVectorParameter>(&Expression))
		{
			return !Vector->bUseCustomPrimitiveData
				|| Reject(Expression, LOCTEXT("PrimitiveVector", "Primitive data is unavailable in a tile bake."));
		}

		FString Class = Expression.GetClass()->GetName();
		Class.RemoveFromStart(TEXT("MaterialExpression"), ESearchCase::CaseSensitive);
		if (Class == TEXT("TextureSample") || Class == TEXT("TextureSampleParameter2D"))
		{
			return ValidateTextureSample(static_cast<const UMaterialExpressionTextureSample&>(Expression), Context);
		}
		const TCHAR* const Supported[] = {TEXT("Constant"), TEXT("Constant2Vector"), TEXT("Constant3Vector"),
			TEXT("Constant4Vector"), TEXT("Add"), TEXT("Subtract"), TEXT("Multiply"), TEXT("Divide"), TEXT("OneMinus"),
			TEXT("Abs"), TEXT("Min"), TEXT("Max"), TEXT("Clamp"), TEXT("Saturate"), TEXT("LinearInterpolate"),
			TEXT("ComponentMask"), TEXT("AppendVector"), TEXT("Frac"), TEXT("Floor"), TEXT("Ceil"), TEXT("Fmod"),
			TEXT("Sine"), TEXT("Cosine"), TEXT("Power"), TEXT("DotProduct"), TEXT("Normalize"), TEXT("SquareRoot"),
			TEXT("Step"), TEXT("SmoothStep"), TEXT("Reroute"), TEXT("NamedRerouteDeclaration")};
		for (const TCHAR* Entry : Supported)
		{
			if (Class == Entry)
			{
				return true;
			}
		}
		return Reject(
			Expression, LOCTEXT("UnsupportedNode", "This expression is outside the supported UV0 tile graph subset."));
	}

	[[nodiscard]] bool ValidateTextureSample(
		const UMaterialExpressionTextureSample& Sample, const FFunctionContext* Context)
	{
		if ((!Sample.Coordinates.Expression && Sample.ConstCoordinate != 0) || Sample.TextureObject.Expression
			|| Sample.AutomaticViewMipBiasValue.Expression)
		{
			return Reject(
				Sample, LOCTEXT("TextureInputs", "Use UV0 and assign an ordinary 2D texture directly on the sample."));
		}
		UTexture* Texture = Sample.Texture;
		if (const UMaterialExpressionTextureSampleParameter* Parameter =
				Cast<UMaterialExpressionTextureSampleParameter>(&Sample))
		{
			if (Context)
			{
				return Reject(Sample,
					LOCTEXT("FunctionTextureParameter", "Use an unambiguous texture parameter on the material root."));
			}
			UTexture* Override = nullptr;
			if (Effective.GetTextureParameterValue(FHashedMaterialParameterInfo(Parameter->ParameterName), Override))
			{
				Texture = Override;
			}
		}
		const UTexture2D* Texture2D = Cast<UTexture2D>(Texture);
		return (IsValid(Texture2D) && !Texture2D->VirtualTextureStreaming)
			|| Reject(Sample, LOCTEXT("TextureType", "Select and resolve a non-virtual 2D texture."));
	}

	[[nodiscard]] bool Reject(const UMaterialExpression& Expression, const FText& Reason) const
	{
		return Fail(*PropertyLabel, &Expression, Reason);
	}

	[[nodiscard]] bool Fail(const TCHAR* Label, const UMaterialExpression* Expression, const FText& Reason) const
	{
		Error = FText::Format(LOCTEXT("GraphIssue", "{0} | {1} | {2}: {3}"), FText::FromString(Effective.GetPathName()),
			FText::FromString(Label), Expression ? FText::FromString(Expression->GetPathName()) : FText::GetEmpty(),
			Reason);
		return false;
	}

	UMaterialInterface& Effective;
	FText& Error;
	FString PropertyLabel;
	using FActiveExpression = TPair<const UMaterialExpression*, const FFunctionContext*>;
	TArray<FActiveExpression, TInlineAllocator<MaxGraphDepth>> Active;
	TMap<FName, bool> SwitchDefaults;
	int32 Visits = 0;
};

bool FVoxelLandSurfaceGraphPreflight::Validate(
	UMaterialInterface& Material, EVoxelLandSurfaceCaptureChannels& Out, FText& Error)
{
	EVoxelLandSurfaceCaptureChannels Channels = EVoxelLandSurfaceCaptureChannels::None;
	if (!FVoxelLandSurfaceGraphWalk(Material, Error).Run(Channels))
	{
		return false;
	}
	Out = Channels;
	return true;
}

#undef LOCTEXT_NAMESPACE
