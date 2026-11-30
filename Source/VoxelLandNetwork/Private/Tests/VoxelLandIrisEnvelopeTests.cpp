#if WITH_DEV_AUTOMATION_TESTS && UE_WITH_IRIS

#include "Protocol/VoxelLandDescriptorEnvelope.h"
#include "Iris/ReplicationState/PropertyNetSerializerInfoRegistry.h"
#include "Iris/Serialization/NetBitStreamReader.h"
#include "Iris/Serialization/NetBitStreamWriter.h"
#include "Iris/Serialization/NetSerializationContext.h"
#include "Iris/Serialization/NetSerializer.h"
#include "Misc/AutomationTest.h"
#include "UObject/Class.h"

class FVoxelLandIrisEnvelopeFixture final
{
public:
	static constexpr uint32 LengthBits = 11;

	static void CheckRejectedHeader(FAutomationTestBase& Test, const UE::Net::FNetSerializer& Serializer,
		uint32 DeclaredLength, uint32 AvailableBits, FName Expected, const TCHAR* Label)
	{
		using namespace UE::Net;
		uint32 Packet[] = {0, 0};
		FNetBitStreamWriter Writer;
		Writer.InitBytes(Packet, sizeof(Packet));
		Writer.WriteBits(DeclaredLength, LengthBits);
		Writer.WriteBits(0x84, 8);
		Writer.CommitWrites();

		TArray<uint64> Target;
		Target.Init(0x0123456789abcdefull, WordCount(Serializer));
		const TArray<uint64> Original = Target;
		FNetBitStreamReader Reader;
		Reader.InitBits(Packet, AvailableBits);
		FNetSerializationContext Context(&Reader);
		FNetDeserializeArgs Args{};
		Args.NetSerializerConfig = Serializer.DefaultConfig;
		Args.Version = Serializer.Version;
		Args.Target = reinterpret_cast<UPTRINT>(Target.GetData());
		Serializer.Deserialize(Context, Args);
		Test.TestEqual(Label, Context.GetError(), Expected);
		Test.TestTrue(TEXT("Rejected data leaves the quantized target untouched"), Target == Original);
	}

	static int32 WordCount(const UE::Net::FNetSerializer& Serializer)
	{
		return static_cast<int32>((Serializer.QuantizedTypeSize + sizeof(uint64) - 1) / sizeof(uint64));
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNativeIrisEnvelopeTest, "VoxelLand.Network.DescriptorEnvelope.Iris",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandNativeIrisEnvelopeTest::RunTest(const FString&)
{
	using namespace UE::Net;
	using FFixture = FVoxelLandIrisEnvelopeFixture;
	const FPropertyNetSerializerInfo* Info = FPropertyNetSerializerInfoRegistry::FindStructSerializerInfo(
		FVoxelLandDescriptorEnvelope::StaticStruct()->GetFName());
	const FNetSerializer* Serializer = Info ? Info->GetNetSerializer(nullptr) : nullptr;
	if (!TestNotNull(TEXT("Iris registered a custom descriptor envelope serializer"), Serializer)
		|| !TestTrue(TEXT("Test storage satisfies the native serializer alignment"),
			Serializer->QuantizedTypeAlignment <= alignof(uint64)))
	{
		return false;
	}

	FVoxelLandDescriptorEnvelope Input;
	Input.Bytes.SetNumUninitialized(FVoxelLandDescriptorEnvelope::MaxBytes);
	for (int32 Index = 0; Index < Input.Bytes.Num(); ++Index)
	{
		Input.Bytes[Index] = static_cast<uint8>(13 * Index + 47);
	}
	FNetSerializationContext QuantizeContext;
	FNetValidateArgs Validate{};
	Validate.NetSerializerConfig = Serializer->DefaultConfig;
	Validate.Version = Serializer->Version;
	Validate.Source = reinterpret_cast<UPTRINT>(&Input);
	TestTrue(TEXT("Native validation accepts the exact upper bound"), Serializer->Validate(QuantizeContext, Validate));

	TArray<uint64> Sent;
	Sent.SetNumZeroed(FFixture::WordCount(*Serializer));
	FNetQuantizeArgs Quantize{};
	Quantize.NetSerializerConfig = Serializer->DefaultConfig;
	Quantize.Version = Serializer->Version;
	Quantize.Source = reinterpret_cast<UPTRINT>(&Input);
	Quantize.Target = reinterpret_cast<UPTRINT>(Sent.GetData());
	Serializer->Quantize(QuantizeContext, Quantize);
	if (!TestFalse(TEXT("The upper bound quantizes successfully"), QuantizeContext.HasErrorOrOverflow()))
	{
		return false;
	}

	constexpr uint32 ExpectedBits = FFixture::LengthBits + 8 * FVoxelLandDescriptorEnvelope::MaxBytes;
	uint32 Packet[(ExpectedBits + 31) / 32] = {};
	FNetBitStreamWriter Writer;
	Writer.InitBytes(Packet, sizeof(Packet));
	FNetSerializationContext SendContext(&Writer);
	FNetSerializeArgs Send{};
	Send.NetSerializerConfig = Serializer->DefaultConfig;
	Send.Version = Serializer->Version;
	Send.Source = reinterpret_cast<UPTRINT>(Sent.GetData());
	Serializer->Serialize(SendContext, Send);
	Writer.CommitWrites();
	TestFalse(TEXT("Native serialization fits the bounded bit stream"), SendContext.HasErrorOrOverflow());
	TestEqual(TEXT("Iris writes an 11-bit length followed by exact bytes"), Writer.GetPosBits(), ExpectedBits);

	TArray<uint64> Received;
	Received.SetNumZeroed(FFixture::WordCount(*Serializer));
	FNetBitStreamReader Reader;
	Reader.InitBits(Packet, Writer.GetPosBits());
	FNetSerializationContext ReceiveContext(&Reader);
	FNetDeserializeArgs Receive{};
	Receive.NetSerializerConfig = Serializer->DefaultConfig;
	Receive.Version = Serializer->Version;
	Receive.Target = reinterpret_cast<UPTRINT>(Received.GetData());
	Serializer->Deserialize(ReceiveContext, Receive);
	if (TestFalse(TEXT("Native deserialization consumes the exact payload"), ReceiveContext.HasErrorOrOverflow()))
	{
		TestEqual(TEXT("Native deserialization consumes every bit"), Reader.GetBitsLeft(), 0u);
		FVoxelLandDescriptorEnvelope Output;
		FNetSerializationContext DequantizeContext;
		FNetDequantizeArgs Dequantize{};
		Dequantize.NetSerializerConfig = Serializer->DefaultConfig;
		Dequantize.Version = Serializer->Version;
		Dequantize.Source = reinterpret_cast<UPTRINT>(Received.GetData());
		Dequantize.Target = reinterpret_cast<UPTRINT>(&Output);
		Serializer->Dequantize(DequantizeContext, Dequantize);
		TestFalse(TEXT("Native upper bound dequantizes"), DequantizeContext.HasErrorOrOverflow());
		TestTrue(TEXT("Every payload byte survives the native bit stream"), Output == Input);
	}

	const TArray<uint64> OriginalQuantized = Sent;
	Input.Bytes.Add(0x42);
	TestFalse(TEXT("Native validation rejects one byte over the upper bound"), Serializer->Validate(QuantizeContext, Validate));
	Serializer->Quantize(QuantizeContext, Quantize);
	TestEqual(TEXT("Overlimit quantize reports an array size error"), QuantizeContext.GetError(), GNetError_ArraySizeTooLarge);
	TestTrue(TEXT("Overlimit quantize leaves the previous target untouched"), Sent == OriginalQuantized);

	FFixture::CheckRejectedHeader(*this, *Serializer, FVoxelLandDescriptorEnvelope::MaxBytes + 1, FFixture::LengthBits,
		GNetError_ArraySizeTooLarge, TEXT("Overlimit wire header is rejected before reading payload"));
	FFixture::CheckRejectedHeader(*this, *Serializer, 2, FFixture::LengthBits + 8,
		GNetError_BitStreamError, TEXT("Underfilled wire payload is rejected"));
	FFixture::CheckRejectedHeader(*this, *Serializer, 2, FFixture::LengthBits - 1,
		GNetError_BitStreamError, TEXT("Truncated length prefix is rejected"));
	return true;
}

#endif
