#if WITH_DEV_AUTOMATION_TESTS

#include "Data/World/Initialization/VoxelLandWorldDescriptor.h"
#include "Misc/AutomationTest.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandWorldDescriptorValidationTest, "VoxelLand.WorldDescriptor.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandWorldDescriptorValidationTest::RunTest(const FString&)
{
	using EResult = EVoxelLandDescriptorValidation;
	FString Error;
	FVoxelLandWorldDescriptor Descriptor;
	Descriptor.RecipeId = TEXT("worlds.rolling-hills.v1");
	Descriptor.WorldInstanceId = FGuid(1, 2, 3, 4);
	Descriptor.Generation = 1;
	constexpr uint64 HighSeedBits = 0xfedcba9876543210ull;
	Descriptor.SeedBits = HighSeedBits;

	FVoxelLandParameterOverride Float;
	Float.ParameterId = FGuid(1, 0, 0, 1);
	Float.Type = EVoxelLandGraphValueType::Float;
	Float.FloatValue = -0.0f;
	Float.IntValue = 71;
	Float.BoolValue = true;
	FVoxelLandParameterOverride Integer;
	Integer.ParameterId = FGuid(1, 0, 0, 2);
	Integer.Type = EVoxelLandGraphValueType::Int32;
	Integer.FloatValue = 1.5f;
	Integer.IntValue = MIN_int32;
	Integer.BoolValue = true;
	FVoxelLandParameterOverride Boolean;
	Boolean.ParameterId = FGuid(1, 0, 0, 3);
	Boolean.Type = EVoxelLandGraphValueType::Bool;
	Boolean.FloatValue = 1.5f;
	Boolean.IntValue = 71;
	Boolean.BoolValue = true;
	Descriptor.Overrides = {Boolean, Float, Integer};

	if (!TestTrue(TEXT("Canonicalize unsorted typed overrides"), Descriptor.Canonicalize(Error) == EResult::Success))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Canonicalization clears the error"), Error.IsEmpty());
	TestEqual(TEXT("The full seed bit pattern survives"), Descriptor.SeedBits, HighSeedBits);
	TestEqual(TEXT("Overrides sort by GUID, first"), Descriptor.Overrides[0].ParameterId, Float.ParameterId);
	TestEqual(TEXT("Overrides sort by GUID, middle"), Descriptor.Overrides[1].ParameterId, Integer.ParameterId);
	TestEqual(TEXT("Overrides sort by GUID, last"), Descriptor.Overrides[2].ParameterId, Boolean.ParameterId);
	uint32 FloatBits = 0;
	FMemory::Memcpy(&FloatBits, &Descriptor.Overrides[0].FloatValue, sizeof(FloatBits));
	TestEqual(TEXT("Negative zero canonicalizes to positive zero"), FloatBits, 0u);
	TestEqual(TEXT("Inactive integer is cleared"), Descriptor.Overrides[0].IntValue, 0);
	TestFalse(TEXT("Inactive bool is cleared"), Descriptor.Overrides[0].BoolValue);
	TestEqual(TEXT("The signed integer minimum survives"), Descriptor.Overrides[1].IntValue, MIN_int32);
	TestEqual(TEXT("Inactive float is cleared"), Descriptor.Overrides[1].FloatValue, 0.f);
	TestTrue(TEXT("The true bool survives"), Descriptor.Overrides[2].BoolValue);
	TestTrue(TEXT("Canonicalization is repeatable"), Descriptor.Canonicalize(Error) == EResult::Success);

	const FString Longest = FString(TEXT("w.")) + FString::ChrN(FVoxelLandWorldDescriptor::MaxRecipeIdLength - 2, 'x');
	TestTrue(TEXT("Recipe at the exact length limit is valid"), FVoxelLandWorldDescriptor::IsValidRecipeId(Longest));
	TestFalse(TEXT("Recipe greater than the length limit fails"), FVoxelLandWorldDescriptor::IsValidRecipeId(Longest + TEXT("x")));
	const TCHAR* const BadRecipes[] = {TEXT("local"), TEXT("A.world"), TEXT("a..b"), TEXT("a.b."),
		TEXT(".a"), TEXT("a.-b"), TEXT("a./b"), TEXT("a.b c"), TEXT("/Game/World")};
	for (const TCHAR* Recipe : BadRecipes)
	{
		TestFalse(FString::Printf(TEXT("Reject malformed recipe %s"), Recipe), FVoxelLandWorldDescriptor::IsValidRecipeId(Recipe));
	}

	FVoxelLandWorldDescriptor Rejected = Descriptor;
	Rejected.RecipeId = TEXT("invalid");
	TestTrue(TEXT("Invalid recipe classification"), Rejected.Validate(Error) == EResult::InvalidRecipeId);
	Rejected = Descriptor;
	++Rejected.ProtocolVersion;
	TestTrue(TEXT("Unsupported protocol classification"), Rejected.Validate(Error) == EResult::UnsupportedProtocol);
	Rejected = Descriptor;
	++Rejected.GenerationVersion;
	TestTrue(TEXT("Unsupported generation contract classification"), Rejected.Validate(Error) == EResult::UnsupportedGeneration);
	Rejected = Descriptor;
	Rejected.WorldInstanceId.Invalidate();
	TestTrue(TEXT("Missing world identity classification"), Rejected.Validate(Error) == EResult::InvalidWorldIdentity);
	Rejected = Descriptor;
	Rejected.Generation = 0;
	TestTrue(TEXT("Missing generation classification"), Rejected.Validate(Error) == EResult::InvalidWorldIdentity);
	Rejected = Descriptor;
	Rejected.GenerationFlags = uint64(1) << 63;
	TestTrue(TEXT("Reserved flag classification"), Rejected.Validate(Error) == EResult::UnsupportedFlags);
	Rejected = Descriptor;
	Rejected.Overrides = {Integer, Float, Float};
	TestTrue(TEXT("Duplicate overrides fail canonicalization"), Rejected.Canonicalize(Error) == EResult::DuplicateOverride);
	TestTrue(TEXT("Invalid input is left in its original order"), Rejected.Overrides[0].ParameterId == Integer.ParameterId);
	Rejected = Descriptor;
	Rejected.Overrides[0].FloatValue = std::numeric_limits<float>::quiet_NaN();
	TestTrue(TEXT("NaN float classification"), Rejected.Validate(Error) == EResult::InvalidOverride);
	Rejected = Descriptor;
	Rejected.Overrides[0].Type = static_cast<EVoxelLandGraphValueType>(MAX_uint8);
	TestTrue(TEXT("Invalid override enum classification"), Rejected.Validate(Error) == EResult::InvalidOverride);
	Rejected = Descriptor;
	Rejected.Overrides[0].ParameterId.Invalidate();
	TestTrue(TEXT("Missing parameter ID classification"), Rejected.Validate(Error) == EResult::InvalidOverride);
	Rejected = Descriptor;
	Rejected.Overrides.Reset();
	for (int32 Index = 1; Index <= FVoxelLandWorldDescriptor::MaxOverrides; ++Index)
	{
		Float.ParameterId = FGuid(1, 2, 4, Index);
		Rejected.Overrides.Add(Float);
	}
	TestTrue(TEXT("Exact override limit is valid"), Rejected.Validate(Error) == EResult::Success);
	Rejected.Overrides.Add(Integer);
	TestTrue(TEXT("Too many overrides classification"), Rejected.Validate(Error) == EResult::TooManyOverrides);
	Rejected = Descriptor;
	Rejected.ExpectedEvidence.PrepassHash = 1;
	TestTrue(TEXT("Empty evidence cannot carry a payload"), Rejected.Validate(Error) == EResult::InvalidEvidence);
	Rejected.ExpectedEvidence.Version = FVoxelLandGenerationEvidence::CurrentVersion;
	Rejected.ExpectedEvidence.WorldExtent = EVoxelLandWorldExtent::Infinite;
	TestTrue(TEXT("A mode without a prepass cannot carry its hash"), Rejected.Validate(Error) == EResult::InvalidEvidence);
	Rejected.ExpectedEvidence.PrepassHash = 0;
	Rejected.ExpectedEvidence.TerrainSource = static_cast<EVoxelLandTerrainSource>(MAX_uint8);
	TestTrue(TEXT("Invalid evidence mode classification"), Rejected.Validate(Error) == EResult::InvalidEvidence);
	return true;
}

#endif
