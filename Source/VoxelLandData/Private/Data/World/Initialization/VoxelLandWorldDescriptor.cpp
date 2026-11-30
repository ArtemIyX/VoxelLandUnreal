#include "Data/World/Initialization/VoxelLandWorldDescriptor.h"

class FVoxelLandDescriptorChecks final
{
public:
	static EVoxelLandDescriptorValidation Fail(
		EVoxelLandDescriptorValidation Code, const TCHAR* Message, FString& OutError)
	{
		OutError = Message;
		return Code;
	}

	static bool ValidateOverride(const FVoxelLandParameterOverride& Override)
	{
		return Override.ParameterId.IsValid()
			&& (Override.Type == EVoxelLandGraphValueType::Int32 || Override.Type == EVoxelLandGraphValueType::Bool
				|| (Override.Type == EVoxelLandGraphValueType::Float && FMath::IsFinite(Override.FloatValue)));
	}

	static bool OrderOverrides(const FVoxelLandParameterOverride& A, const FVoxelLandParameterOverride& B)
	{
		return A.ParameterId < B.ParameterId;
	}
};

bool FVoxelLandWorldDescriptor::IsValidRecipeId(FStringView Id)
{
	if (Id.Len() < 3 || Id.Len() > MaxRecipeIdLength)
	{
		return false;
	}
	bool bHasNamespace = false;
	bool bStartsSegment = true;
	for (const TCHAR Character : Id)
	{
		if (Character == TCHAR('.'))
		{
			if (bStartsSegment)
			{
				return false;
			}
			bHasNamespace = true;
			bStartsSegment = true;
			continue;
		}
		const bool bIsLetter = Character >= TCHAR('a') && Character <= TCHAR('z');
		const bool bIsNumber = Character >= TCHAR('0') && Character <= TCHAR('9');
		if (!bIsLetter && !bIsNumber && (bStartsSegment || (Character != TCHAR('_') && Character != TCHAR('-'))))
		{
			return false;
		}
		bStartsSegment = false;
	}
	return bHasNamespace && !bStartsSegment;
}

EVoxelLandDescriptorValidation FVoxelLandWorldDescriptor::Validate(FString& OutError) const
{
	using EValidation = EVoxelLandDescriptorValidation;
	using FChecks = FVoxelLandDescriptorChecks;
	OutError.Reset();
	if (ProtocolVersion != CurrentProtocolVersion)
	{
		return FChecks::Fail(
			EValidation::UnsupportedProtocol, TEXT("Unsupported VoxelLand descriptor protocol."), OutError);
	}
	if (GenerationVersion != CurrentGenerationVersion)
	{
		return FChecks::Fail(
			EValidation::UnsupportedGeneration, TEXT("Unsupported VoxelLand generation contract."), OutError);
	}
	if (!WorldInstanceId.IsValid() || Generation == 0)
	{
		return FChecks::Fail(
			EValidation::InvalidWorldIdentity, TEXT("Missing VoxelLand world identity or generation."), OutError);
	}
	if (!IsValidRecipeId(RecipeId))
	{
		return FChecks::Fail(
			EValidation::InvalidRecipeId, TEXT("Expected a bounded namespaced VoxelLand recipe ID."), OutError);
	}
	if ((GenerationFlags & ~SupportedGenerationFlags) != 0)
	{
		return FChecks::Fail(EValidation::UnsupportedFlags, TEXT("Unsupported VoxelLand generation flags."), OutError);
	}
	if (Overrides.Num() > MaxOverrides)
	{
		return FChecks::Fail(EValidation::TooManyOverrides, TEXT("Too many VoxelLand descriptor overrides."), OutError);
	}
	for (int32 Index = 0; Index < Overrides.Num(); ++Index)
	{
		const FVoxelLandParameterOverride& Override = Overrides[Index];
		if (!FChecks::ValidateOverride(Override))
		{
			return FChecks::Fail(
				EValidation::InvalidOverride, TEXT("Invalid typed VoxelLand descriptor override."), OutError);
		}
		for (int32 Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Overrides[Earlier].ParameterId == Override.ParameterId)
			{
				return FChecks::Fail(
					EValidation::DuplicateOverride, TEXT("Duplicate VoxelLand descriptor override."), OutError);
			}
		}
	}
	if (!ExpectedEvidence.IsWellFormed())
	{
		return FChecks::Fail(EValidation::InvalidEvidence, TEXT("Invalid VoxelLand generation evidence."), OutError);
	}
	return EValidation::Success;
}

EVoxelLandDescriptorValidation FVoxelLandWorldDescriptor::Canonicalize(FString& OutError)
{
	const EVoxelLandDescriptorValidation Result = Validate(OutError);
	if (Result != EVoxelLandDescriptorValidation::Success)
	{
		return Result;
	}
	Overrides.Sort(FVoxelLandDescriptorChecks::OrderOverrides);
	for (FVoxelLandParameterOverride& Override : Overrides)
	{
		Override.FloatValue = Override.Type == EVoxelLandGraphValueType::Float && Override.FloatValue != 0.0f
								? Override.FloatValue
								: 0.0f;
		Override.IntValue = Override.Type == EVoxelLandGraphValueType::Int32 ? Override.IntValue : 0;
		Override.BoolValue = Override.Type == EVoxelLandGraphValueType::Bool && Override.BoolValue;
	}
	return EVoxelLandDescriptorValidation::Success;
}
