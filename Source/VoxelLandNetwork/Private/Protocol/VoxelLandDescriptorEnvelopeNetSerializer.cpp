#include "Protocol/VoxelLandDescriptorEnvelope.h"

#if UE_WITH_IRIS

#include "Iris/ReplicationState/PropertyNetSerializerInfoRegistry.h"
#include "Iris/Serialization/NetBitStreamReader.h"
#include "Iris/Serialization/NetBitStreamWriter.h"
#include "Iris/Serialization/NetSerializationContext.h"
#include "Iris/Serialization/NetSerializer.h"
#include "Iris/Serialization/NetSerializerDelegates.h"

namespace UE::Net
{
struct FVoxelLandDescriptorEnvelopeNetSerializer
{
	static constexpr uint32 Version = 0;
	static constexpr bool bUseSerializerIsEqual = true;
	static constexpr uint32 LengthBits = 11;

	using SourceType = FVoxelLandDescriptorEnvelope;
	using ConfigType = FNetSerializerConfig;

	struct QuantizedType
	{
		uint16 Length;
		uint8 Bytes[FVoxelLandDescriptorEnvelope::MaxBytes];
	};

	static const ConfigType DefaultConfig;

	static void Serialize(FNetSerializationContext& Context, const FNetSerializeArgs& Args)
	{
		const QuantizedType& Value = *reinterpret_cast<const QuantizedType*>(Args.Source);
		FNetBitStreamWriter* Writer = Context.GetBitStreamWriter();
		Writer->WriteBits(Value.Length, LengthBits);
		for (uint16 Index = 0; Index < Value.Length; ++Index)
		{
			Writer->WriteBits(Value.Bytes[Index], 8);
		}
	}

	static void Deserialize(FNetSerializationContext& Context, const FNetDeserializeArgs& Args)
	{
		FNetBitStreamReader* Reader = Context.GetBitStreamReader();
		const uint32 Length = Reader->ReadBits(LengthBits);
		if (Length > FVoxelLandDescriptorEnvelope::MaxBytes)
		{
			Context.SetError(GNetError_ArraySizeTooLarge);
			return;
		}
		if (Reader->IsOverflown() || Reader->GetBitsLeft() < Length * 8)
		{
			Context.SetError(GNetError_BitStreamError);
			return;
		}
		QuantizedType& Target = *reinterpret_cast<QuantizedType*>(Args.Target);
		Target.Length = uint16(Length);
		for (uint16 Index = 0; Index < Target.Length; ++Index)
		{
			Target.Bytes[Index] = uint8(Reader->ReadBits(8));
		}
	}

	static void Quantize(FNetSerializationContext& Context, const FNetQuantizeArgs& Args)
	{
		const SourceType& Value = *reinterpret_cast<const SourceType*>(Args.Source);
		QuantizedType& Target = *reinterpret_cast<QuantizedType*>(Args.Target);
		if (Value.Bytes.Num() > FVoxelLandDescriptorEnvelope::MaxBytes)
		{
			Context.SetError(GNetError_ArraySizeTooLarge);
			return;
		}
		Target.Length = uint16(Value.Bytes.Num());
		if (Target.Length != 0)
		{
			FMemory::Memcpy(Target.Bytes, Value.Bytes.GetData(), Target.Length);
		}
	}

	static void Dequantize(FNetSerializationContext& Context, const FNetDequantizeArgs& Args)
	{
		const QuantizedType& Value = *reinterpret_cast<const QuantizedType*>(Args.Source);
		SourceType& Target = *reinterpret_cast<SourceType*>(Args.Target);
		if (Value.Length > FVoxelLandDescriptorEnvelope::MaxBytes)
		{
			Context.SetError(GNetError_ArraySizeTooLarge);
			return;
		}
		Target.Bytes.SetNumUninitialized(Value.Length);
		if (Value.Length != 0)
		{
			FMemory::Memcpy(Target.Bytes.GetData(), Value.Bytes, Value.Length);
		}
	}

	static bool IsEqual(FNetSerializationContext&, const FNetIsEqualArgs& Args)
	{
		if (!Args.bStateIsQuantized)
		{
			return *reinterpret_cast<const SourceType*>(Args.Source0)
				== *reinterpret_cast<const SourceType*>(Args.Source1);
		}
		const QuantizedType& A = *reinterpret_cast<const QuantizedType*>(Args.Source0);
		const QuantizedType& B = *reinterpret_cast<const QuantizedType*>(Args.Source1);
		return A.Length == B.Length && FMemory::Memcmp(A.Bytes, B.Bytes, A.Length) == 0;
	}

	static bool Validate(FNetSerializationContext&, const FNetValidateArgs& Args)
	{
		return reinterpret_cast<const SourceType*>(Args.Source)->Bytes.Num() <= FVoxelLandDescriptorEnvelope::MaxBytes;
	}

private:
	class FRegistryDelegates final : private FNetSerializerRegistryDelegates
	{
	public:
		~FRegistryDelegates() override;

	private:
		void OnPreFreezeNetSerializerRegistry() override;
	};

	static FRegistryDelegates RegistryDelegates;
};

UE_NET_DECLARE_SERIALIZER(FVoxelLandDescriptorEnvelopeNetSerializer, );
UE_NET_IMPLEMENT_SERIALIZER(FVoxelLandDescriptorEnvelopeNetSerializer);

const FVoxelLandDescriptorEnvelopeNetSerializer::ConfigType FVoxelLandDescriptorEnvelopeNetSerializer::DefaultConfig;
FVoxelLandDescriptorEnvelopeNetSerializer::FRegistryDelegates
	FVoxelLandDescriptorEnvelopeNetSerializer::RegistryDelegates;

static const FName PropertyNetSerializerRegistry_NAME_VoxelLandDescriptorEnvelope(TEXT("VoxelLandDescriptorEnvelope"));
UE_NET_IMPLEMENT_NAMED_STRUCT_NETSERIALIZER_INFO(
	PropertyNetSerializerRegistry_NAME_VoxelLandDescriptorEnvelope, FVoxelLandDescriptorEnvelopeNetSerializer);

FVoxelLandDescriptorEnvelopeNetSerializer::FRegistryDelegates::~FRegistryDelegates()
{
	UE_NET_UNREGISTER_NETSERIALIZER_INFO(PropertyNetSerializerRegistry_NAME_VoxelLandDescriptorEnvelope);
}

void FVoxelLandDescriptorEnvelopeNetSerializer::FRegistryDelegates::OnPreFreezeNetSerializerRegistry()
{
	UE_NET_REGISTER_NETSERIALIZER_INFO(PropertyNetSerializerRegistry_NAME_VoxelLandDescriptorEnvelope);
}
}

#endif
