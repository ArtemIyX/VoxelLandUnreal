#include "Protocol/VoxelLandDescriptorCodec.h"

#include "Data/Program/Serialization/VoxelLandCanonicalWriter.h"
#include "Data/World/Initialization/VoxelLandWorldDescriptor.h"
#include "Protocol/VoxelLandDescriptorEnvelope.h"
#include <type_traits>

class FVoxelLandDescriptorReader final
{
public:
	explicit FVoxelLandDescriptorReader(TConstArrayView<uint8> InBytes)
		: Bytes(InBytes)
	{
	}

	template <typename T> bool Read(T& Value)
	{
		static_assert(std::is_unsigned_v<T>);
		constexpr int32 Width = int32(sizeof(T));
		if (Bytes.Num() - Offset < Width)
		{
			return false;
		}
		Value = 0;
		for (int32 Index = 0; Index < Width; ++Index)
		{
			Value |= T(Bytes[Offset++]) << (8 * Index);
		}
		return true;
	}

	bool ReadGuid(FGuid& Value) { return Read(Value.A) && Read(Value.B) && Read(Value.C) && Read(Value.D); }

	bool ReadRecipe(TCHAR* Output, uint8& Length)
	{
		if (!Read(Length) || Length == 0 || Length > FVoxelLandWorldDescriptor::MaxRecipeIdLength
			|| Bytes.Num() - Offset < Length)
		{
			return false;
		}
		for (uint8 Index = 0; Index < Length; ++Index)
		{
			Output[Index] = TCHAR(Bytes[Offset++]);
		}
		return FVoxelLandWorldDescriptor::IsValidRecipeId(FStringView(Output, Length));
	}

	bool ReadOverride(FVoxelLandParameterOverride& Override)
	{
		uint8 Type = 0;
		if (!ReadGuid(Override.ParameterId) || !Override.ParameterId.IsValid() || !Read(Type))
		{
			return false;
		}
		Override.Type = EVoxelLandGraphValueType(Type);
		if (Override.Type == EVoxelLandGraphValueType::Bool)
		{
			uint8 Value = 0;
			if (!Read(Value) || Value > 1)
			{
				return false;
			}
			Override.BoolValue = Value != 0;
			return true;
		}
		uint32 Bits = 0;
		if (!Read(Bits))
		{
			return false;
		}
		if (Override.Type == EVoxelLandGraphValueType::Float)
		{
			FMemory::Memcpy(&Override.FloatValue, &Bits, sizeof(Bits));
			return FMath::IsFinite(Override.FloatValue) && Bits != 0x80000000u;
		}
		if (Override.Type == EVoxelLandGraphValueType::Int32)
		{
			FMemory::Memcpy(&Override.IntValue, &Bits, sizeof(Bits));
			return true;
		}
		return false;
	}

	bool ReadEvidence(FVoxelLandGenerationEvidence& Evidence)
	{
		uint8 Source = 0;
		uint8 Extent = 0;
		if (!Read(Evidence.Version) || Evidence.Version == 0 || !Read(Source) || !Read(Extent)
			|| !Read(Evidence.ProgramFingerprint) || !Read(Evidence.RecipeFingerprint)
			|| !Read(Evidence.GenerationFingerprint) || !Read(Evidence.PrepassHash))
		{
			return false;
		}
		Evidence.TerrainSource = EVoxelLandTerrainSource(Source);
		Evidence.WorldExtent = EVoxelLandWorldExtent(Extent);
		return Evidence.IsWellFormed();
	}

	bool IsAtEnd() const { return Offset == Bytes.Num(); }

private:
	TConstArrayView<uint8> Bytes;
	int32 Offset = 0;
};

class FVoxelLandDescriptorWriter final
{
public:
	static void WriteGuid(FCanonicalWriter& Writer, const FGuid& Guid)
	{
		Writer.U32(Guid.A);
		Writer.U32(Guid.B);
		Writer.U32(Guid.C);
		Writer.U32(Guid.D);
	}

	static void Write64(FCanonicalWriter& Writer, uint64 Value)
	{
		Writer.U32(uint32(Value));
		Writer.U32(uint32(Value >> 32));
	}

	static void WriteEvidence(FCanonicalWriter& Writer, const FVoxelLandGenerationEvidence& Evidence)
	{
		Writer.U32(Evidence.Version);
		Writer.U8(uint8(Evidence.TerrainSource));
		Writer.U8(uint8(Evidence.WorldExtent));
		Write64(Writer, Evidence.ProgramFingerprint);
		Write64(Writer, Evidence.RecipeFingerprint);
		Write64(Writer, Evidence.GenerationFingerprint);
		Write64(Writer, Evidence.PrepassHash);
	}

	static void WriteOverride(FCanonicalWriter& Writer, const FVoxelLandParameterOverride& Override)
	{
		WriteGuid(Writer, Override.ParameterId);
		Writer.U8(uint8(Override.Type));
		switch (Override.Type)
		{
			case EVoxelLandGraphValueType::Float:
				Writer.Float(Override.FloatValue);
				break;
			case EVoxelLandGraphValueType::Int32:
				Writer.U32(uint32(Override.IntValue));
				break;
			case EVoxelLandGraphValueType::Bool:
				Writer.U8(Override.BoolValue ? 1 : 0);
				break;
			default:
				checkNoEntry();
				break;
		}
	}
};

bool FVoxelLandDescriptorCodec::Encode(
	const FVoxelLandWorldDescriptor& Descriptor, FVoxelLandDescriptorEnvelope& Out, FString& Error)
{
	using FWriter = FVoxelLandDescriptorWriter;
	if (Descriptor.Validate(Error) != EVoxelLandDescriptorValidation::Success)
	{
		return false;
	}
	if (Descriptor.ExpectedEvidence.Version == 0)
	{
		Error = TEXT("Network descriptors require prepared generation evidence.");
		return false;
	}
	FVoxelLandWorldDescriptor Canonical = Descriptor;
	if (Canonical.Canonicalize(Error) != EVoxelLandDescriptorValidation::Success)
	{
		return false;
	}
	FCanonicalWriter Writer;
	Writer.Bytes.Reserve(FVoxelLandDescriptorEnvelope::MaxBytes);
	Writer.U32(Canonical.ProtocolVersion);
	Writer.U32(Canonical.GenerationVersion);
	FWriter::WriteGuid(Writer, Canonical.WorldInstanceId);
	FWriter::Write64(Writer, Canonical.Generation);
	Writer.U8(uint8(Canonical.RecipeId.Len()));
	for (const TCHAR Character : Canonical.RecipeId)
	{
		Writer.U8(uint8(Character));
	}
	FWriter::Write64(Writer, Canonical.SeedBits);
	FWriter::Write64(Writer, Canonical.GenerationFlags);
	Writer.U8(uint8(Canonical.Overrides.Num()));
	for (const FVoxelLandParameterOverride& Override : Canonical.Overrides)
	{
		FWriter::WriteOverride(Writer, Override);
	}
	FWriter::WriteEvidence(Writer, Canonical.ExpectedEvidence);
	if (Writer.Bytes.Num() > FVoxelLandDescriptorEnvelope::MaxBytes)
	{
		Error = TEXT("VoxelLand descriptor exceeds the network envelope limit.");
		return false;
	}
	Out.Bytes = MoveTemp(Writer.Bytes);
	return true;
}

bool FVoxelLandDescriptorCodec::Decode(
	const FVoxelLandDescriptorEnvelope& Envelope, FVoxelLandWorldDescriptor& Out, FString& Error)
{
	Error.Reset();
	if (Envelope.Bytes.IsEmpty() || Envelope.Bytes.Num() > FVoxelLandDescriptorEnvelope::MaxBytes)
	{
		Error = TEXT("Invalid VoxelLand descriptor envelope size.");
		return false;
	}
	FVoxelLandDescriptorReader Reader(Envelope.Bytes);
	FVoxelLandWorldDescriptor Candidate;
	if (!Reader.Read(Candidate.ProtocolVersion)
		|| Candidate.ProtocolVersion != FVoxelLandWorldDescriptor::CurrentProtocolVersion
		|| !Reader.Read(Candidate.GenerationVersion)
		|| Candidate.GenerationVersion != FVoxelLandWorldDescriptor::CurrentGenerationVersion)
	{
		Error = TEXT("Unsupported or missing VoxelLand descriptor version.");
		return false;
	}
	TCHAR Recipe[FVoxelLandWorldDescriptor::MaxRecipeIdLength] = {};
	uint8 RecipeLength = 0;
	uint8 OverrideCount = 0;
	if (!Reader.ReadGuid(Candidate.WorldInstanceId) || !Candidate.WorldInstanceId.IsValid()
		|| !Reader.Read(Candidate.Generation) || Candidate.Generation == 0 || !Reader.ReadRecipe(Recipe, RecipeLength)
		|| !Reader.Read(Candidate.SeedBits) || !Reader.Read(Candidate.GenerationFlags)
		|| (Candidate.GenerationFlags & ~FVoxelLandWorldDescriptor::SupportedGenerationFlags) != 0
		|| !Reader.Read(OverrideCount) || OverrideCount > FVoxelLandWorldDescriptor::MaxOverrides)
	{
		Error = TEXT("Invalid VoxelLand descriptor identity, recipe, or override count.");
		return false;
	}
	FVoxelLandParameterOverride Overrides[FVoxelLandWorldDescriptor::MaxOverrides];
	for (uint8 Index = 0; Index < OverrideCount; ++Index)
	{
		if (!Reader.ReadOverride(Overrides[Index])
			|| (Index > 0 && !(Overrides[Index - 1].ParameterId < Overrides[Index].ParameterId)))
		{
			Error = TEXT("Invalid or noncanonical VoxelLand descriptor override.");
			return false;
		}
	}
	if (!Reader.ReadEvidence(Candidate.ExpectedEvidence) || !Reader.IsAtEnd())
	{
		Error = TEXT("Invalid VoxelLand descriptor evidence or trailing data.");
		return false;
	}
	Candidate.RecipeId = FString(RecipeLength, Recipe);
	Candidate.Overrides.Append(Overrides, OverrideCount);
	Out = MoveTemp(Candidate);
	return true;
}
