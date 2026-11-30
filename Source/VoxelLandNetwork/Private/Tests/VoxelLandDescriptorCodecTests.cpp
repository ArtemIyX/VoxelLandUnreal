#if WITH_DEV_AUTOMATION_TESTS

#include "Protocol/VoxelLandDescriptorCodec.h"

#include "Configuration/VoxelLandNetworkSettings.h"
#include "Data/World/Initialization/VoxelLandWorldDescriptor.h"
#include "Protocol/VoxelLandDescriptorEnvelope.h"
#include "Protocol/VoxelLandSpawnTicket.h"
#include "Session/VoxelLandSessionDescriptorActor.h"
#include "Session/VoxelLandSessionSubsystem.h"
#include "Engine/ChildConnection.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"

class FVoxelLandDescriptorCodecFixture final
{
public:
	static constexpr int32 ContractVersionOffset = 4;
	static constexpr int32 InstanceIdOffset = 8;
	static constexpr int32 GenerationOffset = 24;
	static constexpr int32 RecipeLengthOffset = 32;
	static constexpr int32 RecipeOffset = 33;
	static constexpr int32 FlagsOffset = 47;
	static constexpr int32 OverrideCountOffset = 55;
	static constexpr int32 FloatOffset = 56;
	static constexpr int32 IntOffset = 77;
	static constexpr int32 BoolOffset = 98;
	static constexpr int32 TypeInOverride = 16;
	static constexpr int32 ValueInOverride = 17;
	static constexpr int32 EvidenceOffset = 116;
	static constexpr int32 EvidenceSourceOffset = 120;
	static constexpr int32 EvidenceExtentOffset = 121;
	static constexpr int32 ScalarOverrideSize = 21;
	static constexpr int32 GoldenSize = 154;

	static FVoxelLandDescriptorEnvelope Golden()
	{
		// Frozen v1 little-endian wire fixture, independent of the production codec.
		static constexpr uint8 Bytes[] = {
			0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
			0x04, 0x03, 0x02, 0x01, 0x44, 0x33, 0x22, 0x11, 0xef, 0xcd, 0xab, 0x89, 0x0d, 0x0c, 0x0b, 0x0a,
			0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
			0x06, 0x6d, 0x2e, 0x74, 0x65, 0x73, 0x74,
			0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			0x03,
			0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
			0x00, 0x00, 0xc0, 0xbf,
			0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
			0x00, 0x00, 0x00, 0x80,
			0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x01,
			0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
			0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11,
			0x28, 0x27, 0x26, 0x25, 0x24, 0x23, 0x22, 0x21, 0x38, 0x37, 0x36, 0x35, 0x34, 0x33, 0x32, 0x31
		};
		static_assert(UE_ARRAY_COUNT(Bytes) == GoldenSize);
		FVoxelLandDescriptorEnvelope Envelope;
		Envelope.Bytes.Append(Bytes, UE_ARRAY_COUNT(Bytes));
		return Envelope;
	}

	static FVoxelLandWorldDescriptor Make()
	{
		FVoxelLandWorldDescriptor Result;
		Result.WorldInstanceId = FGuid(0x01020304, 0x11223344, 0x89abcdef, 0x0a0b0c0d);
		Result.Generation = 0x1122334455667788ull;
		Result.RecipeId = TEXT("m.test");
		Result.SeedBits = 0xfedcba9876543210ull;

		FVoxelLandParameterOverride Boolean;
		Boolean.ParameterId = FGuid(1, 0, 0, 3);
		Boolean.Type = EVoxelLandGraphValueType::Bool;
		Boolean.BoolValue = true;
		Boolean.FloatValue = 3.f;
		FVoxelLandParameterOverride Integer;
		Integer.ParameterId = FGuid(1, 0, 0, 2);
		Integer.Type = EVoxelLandGraphValueType::Int32;
		Integer.IntValue = MIN_int32;
		Integer.BoolValue = true;
		FVoxelLandParameterOverride Float;
		Float.ParameterId = FGuid(1, 0, 0, 1);
		Float.Type = EVoxelLandGraphValueType::Float;
		Float.FloatValue = -1.5f;
		Float.IntValue = 3;
		Result.Overrides = {Boolean, Integer, Float};

		Result.ExpectedEvidence.Version = 1;
		Result.ExpectedEvidence.TerrainSource = EVoxelLandTerrainSource::HeightTerrain;
		Result.ExpectedEvidence.WorldExtent = EVoxelLandWorldExtent::Finite;
		Result.ExpectedEvidence.ProgramFingerprint = 0x0102030405060708ull;
		Result.ExpectedEvidence.RecipeFingerprint = 0x1112131415161718ull;
		Result.ExpectedEvidence.GenerationFingerprint = 0x2122232425262728ull;
		Result.ExpectedEvidence.PrepassHash = 0x3132333435363738ull;
		return Result;
	}

	static void Reject(FAutomationTestBase& Test, const FVoxelLandDescriptorEnvelope& Envelope, const FString& Label)
	{
		FVoxelLandWorldDescriptor Protected;
		Protected.WorldInstanceId = FGuid(47, 11, 58, 23);
		Protected.Generation = 99;
		Protected.RecipeId = TEXT("keep.prior");
		Protected.SeedBits = MAX_uint64;
		FString Error;
		Test.TestFalse(Label, FVoxelLandDescriptorCodec::Decode(Envelope, Protected, Error));
		Test.TestTrue(TEXT("Failure includes a developer diagnostic"), !Error.IsEmpty());
		Test.TestTrue(TEXT("Failure leaves the output descriptor untouched"),
			Protected.WorldInstanceId == FGuid(47, 11, 58, 23) && Protected.Generation == 99
				&& Protected.RecipeId == TEXT("keep.prior") && Protected.SeedBits == MAX_uint64
				&& Protected.Overrides.IsEmpty() && Protected.ExpectedEvidence.Version == 0);
	}

	static void RejectByte(FAutomationTestBase& Test, int32 Offset, uint8 Byte, const TCHAR* Label)
	{
		FVoxelLandDescriptorEnvelope Mutated = Golden();
		Mutated.Bytes[Offset] = Byte;
		Reject(Test, Mutated, Label);
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDescriptorCodecRoundTripTest, "VoxelLand.Network.DescriptorCodec.Golden",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDescriptorCodecRoundTripTest::RunTest(const FString&)
{
	using FFixture = FVoxelLandDescriptorCodecFixture;
	const FVoxelLandWorldDescriptor Source = FFixture::Make();
	const FVoxelLandDescriptorEnvelope Golden = FFixture::Golden();
	FVoxelLandDescriptorEnvelope Encoded;
	FString Error;
	if (!TestTrue(TEXT("The unsorted descriptor encodes"), FVoxelLandDescriptorCodec::Encode(Source, Encoded, Error)))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("The exact v1 bytes match the independent fixture"), Encoded == Golden);
	TestTrue(TEXT("Encoding does not sort caller state in place"), Source.Overrides[0].Type == EVoxelLandGraphValueType::Bool);

	FVoxelLandWorldDescriptor Ordered = Source;
	Ordered.Overrides.Swap(0, 2);
	Ordered.Overrides[0].IntValue = MAX_int32;
	Ordered.Overrides[1].BoolValue = false;
	Ordered.Overrides[2].FloatValue = -456.f;
	TestTrue(TEXT("Sorted equivalent descriptor encodes"), FVoxelLandDescriptorCodec::Encode(Ordered, Encoded, Error));
	TestTrue(TEXT("Order and unused typed fields do not affect bytes"), Encoded == Golden);

	FVoxelLandWorldDescriptor Decoded;
	if (!TestTrue(TEXT("The independent golden bytes decode"), FVoxelLandDescriptorCodec::Decode(Golden, Decoded, Error))
		|| !TestEqual(TEXT("Three named overrides are decoded"), Decoded.Overrides.Num(), 3))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("All world GUID fields survive"), Decoded.WorldInstanceId, Source.WorldInstanceId);
	TestEqual(TEXT("All generation bits survive"), Decoded.Generation, Source.Generation);
	TestEqual(TEXT("All seed bits survive"), Decoded.SeedBits, Source.SeedBits);
	TestEqual(TEXT("Recipe characters survive"), Decoded.RecipeId, Source.RecipeId);
	TestEqual(TEXT("All flags survive"), Decoded.GenerationFlags, Source.GenerationFlags);
	TestTrue(TEXT("Evidence terrain mode and all four hashes survive"), Decoded.ExpectedEvidence == Source.ExpectedEvidence);
	TestTrue(TEXT("Float record ID and value are explicit"),
		Decoded.Overrides[0].ParameterId == FGuid(1, 0, 0, 1) && Decoded.Overrides[0].Type == EVoxelLandGraphValueType::Float
			&& Decoded.Overrides[0].FloatValue == -1.5f);
	TestTrue(TEXT("Int32 record preserves the signed minimum"),
		Decoded.Overrides[1].ParameterId == FGuid(1, 0, 0, 2) && Decoded.Overrides[1].Type == EVoxelLandGraphValueType::Int32
			&& Decoded.Overrides[1].IntValue == MIN_int32);
	TestTrue(TEXT("Bool record preserves true"),
		Decoded.Overrides[2].ParameterId == FGuid(1, 0, 0, 3) && Decoded.Overrides[2].Type == EVoxelLandGraphValueType::Bool
			&& Decoded.Overrides[2].BoolValue);

	Ordered.Overrides[0].FloatValue = -0.0f;
	if (TestTrue(TEXT("Negative zero is legal in authored input"), FVoxelLandDescriptorCodec::Encode(Ordered, Encoded, Error)))
	{
		uint32 ZeroBits = MAX_uint32;
		FMemory::Memcpy(&ZeroBits, &Encoded.Bytes[FFixture::FloatOffset + FFixture::ValueInOverride], sizeof(ZeroBits));
		TestEqual(TEXT("Wire float zero has only one canonical representation"), ZeroBits, 0u);
	}

	FVoxelLandWorldDescriptor Largest = Source;
	Largest.RecipeId = FString(TEXT("m.")) + FString::ChrN(FVoxelLandWorldDescriptor::MaxRecipeIdLength - 2, TCHAR('r'));
	Largest.Overrides.Reset();
	for (int32 Index = FVoxelLandWorldDescriptor::MaxOverrides; Index > 0; --Index)
	{
		FVoxelLandParameterOverride& Override = Largest.Overrides.AddDefaulted_GetRef();
		Override.ParameterId = FGuid(1, 0, 0, Index);
		Override.FloatValue = float(Index);
	}
	if (TestTrue(TEXT("The longest recipe and maximum override count fit"), FVoxelLandDescriptorCodec::Encode(Largest, Encoded, Error)))
	{
		TestEqual(TEXT("The maximum v1 payload has no hidden padding"), Encoded.Bytes.Num(), 688);
		if (TestTrue(TEXT("The maximum payload decodes"), FVoxelLandDescriptorCodec::Decode(Encoded, Decoded, Error)))
		{
			TestEqual(TEXT("The longest allowed recipe survives"), Decoded.RecipeId, Largest.RecipeId);
			TestEqual(TEXT("All maximum-size overrides survive"), Decoded.Overrides.Num(), Largest.Overrides.Num());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDescriptorCodecRejectionTest, "VoxelLand.Network.DescriptorCodec.Rejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDescriptorCodecRejectionTest::RunTest(const FString&)
{
	using FFixture = FVoxelLandDescriptorCodecFixture;
	const FVoxelLandDescriptorEnvelope Golden = FFixture::Golden();
	for (int32 Length = 0; Length < Golden.Bytes.Num(); ++Length)
	{
		FVoxelLandDescriptorEnvelope Truncated;
		Truncated.Bytes.Append(Golden.Bytes.GetData(), Length);
		FFixture::Reject(*this, Truncated, FString::Printf(TEXT("Reject prefix at length %d"), Length));
	}

	FFixture::RejectByte(*this, 0, 2, TEXT("Unsupported protocol"));
	FFixture::RejectByte(*this, FFixture::ContractVersionOffset, 2, TEXT("Unsupported generation contract"));
	FFixture::RejectByte(*this, FFixture::RecipeLengthOffset, 0, TEXT("Empty recipe"));
	FFixture::RejectByte(*this, FFixture::RecipeLengthOffset, 97, TEXT("Too many recipe bytes"));
	FFixture::RejectByte(*this, FFixture::RecipeOffset, 0xff, TEXT("Recipe contains bytes outside the ID alphabet"));
	FFixture::RejectByte(*this, FFixture::FlagsOffset + 7, 0x80, TEXT("Unsupported high flag"));
	FFixture::RejectByte(*this, FFixture::OverrideCountOffset, 25, TEXT("Too many overrides"));
	FFixture::RejectByte(*this, FFixture::FloatOffset + FFixture::TypeInOverride, 3, TEXT("Surface is not a wire type"));
	FFixture::RejectByte(*this, FFixture::IntOffset + FFixture::TypeInOverride, 0xff, TEXT("Unknown wire type"));
	FFixture::RejectByte(*this, FFixture::BoolOffset + FFixture::ValueInOverride, 2, TEXT("Noncanonical bool"));
	FFixture::RejectByte(*this, FFixture::EvidenceOffset, 0, TEXT("Unprepared network evidence"));
	FFixture::RejectByte(*this, FFixture::EvidenceOffset, 2, TEXT("Unsupported evidence version"));
	FFixture::RejectByte(*this, FFixture::EvidenceSourceOffset, 0xff, TEXT("Unknown terrain source"));
	FFixture::RejectByte(*this, FFixture::EvidenceExtentOffset, 0xff, TEXT("Unknown world extent"));
	FFixture::RejectByte(*this, FFixture::EvidenceExtentOffset, 1, TEXT("Infinite Height cannot encode a prepass"));

	FVoxelLandDescriptorEnvelope Mutated = Golden;
	FMemory::Memzero(Mutated.Bytes.GetData() + FFixture::InstanceIdOffset, FFixture::GenerationOffset - FFixture::InstanceIdOffset);
	FFixture::Reject(*this, Mutated, TEXT("Zero world ID"));
	Mutated = Golden;
	FMemory::Memzero(Mutated.Bytes.GetData() + FFixture::GenerationOffset, FFixture::RecipeLengthOffset - FFixture::GenerationOffset);
	FFixture::Reject(*this, Mutated, TEXT("Zero generation"));

	Mutated = Golden;
	FMemory::Memcpy(Mutated.Bytes.GetData() + FFixture::IntOffset,
		Golden.Bytes.GetData() + FFixture::FloatOffset, FFixture::TypeInOverride);
	FFixture::Reject(*this, Mutated, TEXT("Duplicate override IDs"));

	Mutated = Golden;
	FMemory::Memcpy(Mutated.Bytes.GetData() + FFixture::FloatOffset,
		Golden.Bytes.GetData() + FFixture::IntOffset, FFixture::ScalarOverrideSize);
	FMemory::Memcpy(Mutated.Bytes.GetData() + FFixture::IntOffset,
		Golden.Bytes.GetData() + FFixture::FloatOffset, FFixture::ScalarOverrideSize);
	FFixture::Reject(*this, Mutated, TEXT("Noncanonical override order"));

	Mutated = Golden;
	const uint8 NegativeZero[] = {0x00, 0x00, 0x00, 0x80};
	FMemory::Memcpy(Mutated.Bytes.GetData() + FFixture::FloatOffset + FFixture::ValueInOverride, NegativeZero, sizeof(NegativeZero));
	FFixture::Reject(*this, Mutated, TEXT("Negative zero has no wire representation"));
	Mutated = Golden;
	const uint8 NaN[] = {0x00, 0x00, 0xc0, 0x7f};
	FMemory::Memcpy(Mutated.Bytes.GetData() + FFixture::FloatOffset + FFixture::ValueInOverride, NaN, sizeof(NaN));
	FFixture::Reject(*this, Mutated, TEXT("NaN is rejected"));

	Mutated = Golden;
	Mutated.Bytes.Add(0);
	FFixture::Reject(*this, Mutated, TEXT("Any trailing byte is rejected"));
	Mutated.Bytes.SetNumZeroed(FVoxelLandDescriptorEnvelope::MaxBytes + 1);
	FFixture::Reject(*this, Mutated, TEXT("Overlong envelope is rejected at preflight"));

	FVoxelLandWorldDescriptor Descriptor = FFixture::Make();
	Descriptor.ExpectedEvidence = {};
	FString Error;
	Mutated = Golden;
	TestFalse(TEXT("Authority cannot encode a descriptor without prepared evidence"),
		FVoxelLandDescriptorCodec::Encode(Descriptor, Mutated, Error));
	TestTrue(TEXT("An encode error preserves the previous envelope"), Mutated == Golden);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandSpawnTicketValidationTest, "VoxelLand.Network.SpawnTicket",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDescriptorReplacementTest, "VoxelLand.Network.DescriptorReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDescriptorReplacementTest::RunTest(const FString&)
{
	using ECode = EVoxelLandAdmissionCode;
	using FFixture = FVoxelLandDescriptorCodecFixture;
	const FString PackageName = TEXT("/Game/VoxelLandTests/DescriptorReplacement_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UVoxelLandNetworkSettings& Settings = *GetMutableDefault<UVoxelLandNetworkSettings>();
	FVoxelLandMapBinding Binding;
	Binding.Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(PackageName + TEXT(".SessionWorld")));
	Binding.RecipeId = FFixture::Make().RecipeId;
	TGuardValue<TArray<FVoxelLandMapBinding>> Bindings(Settings.MapBindings, TArray<FVoxelLandMapBinding>{Binding});
	TGuardValue<TArray<FVoxelLandRecipeRegistration>> Recipes(Settings.Recipes, TArray<FVoxelLandRecipeRegistration>());

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SessionWorld"), CreatePackage(*PackageName));
	if (!TestNotNull(TEXT("A transient Game world exists"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		if (UNetDriver* Driver = World->GetNetDriver())
		{
			Driver->ServerConnection = nullptr;
		}
		World->SetNetDriver(nullptr);
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	World->InitializeActorsForPlay(FURL());

	UVoxelLandSessionSubsystem* Session = World->GetSubsystem<UVoxelLandSessionSubsystem>();
	AVoxelLandSessionDescriptorActor* Original = World->SpawnActor<AVoxelLandSessionDescriptorActor>();
	AVoxelLandSessionDescriptorActor* Replacement = World->SpawnActor<AVoxelLandSessionDescriptorActor>();
	AVoxelLandSessionDescriptorActor* Ignored = World->SpawnActor<AVoxelLandSessionDescriptorActor>();
	UClass* DriverClass = LoadClass<UNetDriver>(nullptr, TEXT("/Script/OnlineSubsystemUtils.IpNetDriver"));
	if (!TestNotNull(TEXT("The client world has a session subsystem"), Session)
		|| !TestNotNull(TEXT("The original descriptor proxy exists"), Original)
		|| !TestNotNull(TEXT("The replacement descriptor proxy exists"), Replacement)
		|| !TestNotNull(TEXT("An unrelated descriptor proxy exists"), Ignored)
		|| !TestNotNull(TEXT("The engine IP driver class exists"), DriverClass))
	{
		return false;
	}

	// Only the client net mode is needed here. No driver initialization, network I/O, or ticking.
	UNetDriver* Driver = NewObject<UNetDriver>(World, DriverClass);
	Driver->ServerConnection = NewObject<UChildConnection>(Driver);
	World->SetNetDriver(Driver);
	if (!TestTrue(TEXT("The actual transport source gate sees a bound client"), World->GetNetMode() == NM_Client
		&& Session->RequiresAdmission() && Session->IsClientTransportSource(*Original)))
	{
		return false;
	}

	const FVoxelLandDescriptorEnvelope Canonical = FFixture::Golden();
	FVoxelLandWorldDescriptor Changed = FFixture::Make();
	FVoxelLandDescriptorEnvelope Stale;
	FVoxelLandDescriptorEnvelope Foreign;
	FVoxelLandDescriptorEnvelope Conflict;
	FString Error;
	--Changed.Generation;
	if (!TestTrue(TEXT("Stale generation encodes"), FVoxelLandDescriptorCodec::Encode(Changed, Stale, Error)))
	{
		return false;
	}
	Changed = FFixture::Make();
	Changed.WorldInstanceId = FGuid(2, 3, 4, 5);
	if (!TestTrue(TEXT("Foreign world encodes"), FVoxelLandDescriptorCodec::Encode(Changed, Foreign, Error)))
	{
		return false;
	}
	Changed = FFixture::Make();
	++Changed.SeedBits;
	if (!TestTrue(TEXT("Conflicting same-generation descriptor encodes"),
		FVoxelLandDescriptorCodec::Encode(Changed, Conflict, Error)))
	{
		return false;
	}

	const auto StartScenario = [&]()
	{
		Session->StopSession();
		// Each ordering represents a fresh client connection in the same fixture world.
		Session->SeenClientWorldInstanceId.Invalidate();
		Session->SeenClientGeneration = 0;
		Session->Activate(*World);
		Session->SetStatus(ECode::WaitingForDescriptor);
		Session->ReceiveDescriptor(*Original, Canonical);
	};

	for (const bool bReplacementArrivesFirst : {true, false})
	{
		StartScenario();
		Session->ReceiveDescriptor(*Original, Canonical);
		TestTrue(TEXT("Repeated delivery from one proxy is idempotent"),
			Session->DescriptorActor.Get() == Original && !Session->ClientDescriptorReplacement.IsValid());

		Session->SetStatus(ECode::PreparingTerrain);
		const uint64 Serial = Session->ActivationSerial;
		if (bReplacementArrivesFirst)
		{
			Session->ReceiveDescriptor(*Replacement, Canonical);
		}
		Session->RetireClientDescriptor(*Original);
		if (bReplacementArrivesFirst)
		{
			TestTrue(TEXT("An overlapping replacement preserves preparation"),
				Session->GetAdmissionStatus().Code == ECode::PreparingTerrain && Session->ActivationSerial == Serial);
		}
		else
		{
			TestTrue(TEXT("Losing the only live source pauses preparation"),
				Session->GetAdmissionStatus().Code == ECode::WaitingForDescriptor && Session->ActivationSerial > Serial
					&& !Session->DescriptorActor.IsValid() && Session->ClientEnvelope == Canonical);
			Session->ReceiveDescriptor(*Replacement, Canonical);
		}
		TestTrue(TEXT("Both arrival orderings retain one live canonical replacement"),
			Session->DescriptorActor.Get() == Replacement && !Session->ClientDescriptorReplacement.IsValid()
				&& Session->ClientEnvelope == Canonical);
		Session->ReceiveDescriptor(*Ignored, Stale);
		Session->ReceiveDescriptor(*Ignored, Foreign);
		TestTrue(TEXT("Stale and foreign deliveries cannot replace the live source"),
			Session->DescriptorActor.Get() == Replacement && !Session->ClientDescriptorReplacement.IsValid()
				&& Session->ClientEnvelope == Canonical);
	}

	StartScenario();
	Session->ReceiveDescriptor(*Replacement, Canonical);
	Session->ReceiveDescriptor(*Ignored, Canonical);
	Session->ReceiveDescriptor(*Original, Canonical);
	TestTrue(TEXT("Only the newest equivalent standby proxy is retained"),
		Session->DescriptorActor.Get() == Original && Session->ClientDescriptorReplacement.Get() == Ignored);
	Session->RetireClientDescriptor(*Replacement);
	Session->RetireClientDescriptor(*Original);
	TestTrue(TEXT("Retiring a superseded standby leaves the newest replacement eligible"),
		Session->DescriptorActor.Get() == Ignored && !Session->ClientDescriptorReplacement.IsValid());

	for (const bool bRetiresFirst : {true, false})
	{
		StartScenario();
		Session->SetStatus(ECode::PreparingTerrain);
		if (bRetiresFirst)
		{
			Session->RetireClientDescriptor(*Original);
		}
		Session->ReceiveDescriptor(*Replacement, Conflict);
		if (!bRetiresFirst)
		{
			Session->RetireClientDescriptor(*Original);
		}
		TestTrue(TEXT("Conflicting bytes for the same generation are terminal in either order"),
			Session->GetAdmissionStatus().Code == ECode::DescriptorRejected && Session->ClientEnvelope == Canonical);
		Session->ReceiveDescriptor(*Replacement, Canonical);
		TestTrue(TEXT("Further delivery cannot clear the terminal conflict"),
			Session->GetAdmissionStatus().Code == ECode::DescriptorRejected && !Session->DescriptorActor.IsValid());
	}
	return true;
}

bool FVoxelLandSpawnTicketValidationTest::RunTest(const FString&)
{
	const FVoxelLandWorldDescriptor Descriptor = FVoxelLandDescriptorCodecFixture::Make();
	FVoxelLandSpawnTicket Ticket;
	TestFalse(TEXT("An empty ticket is invalid"), Ticket.IsValid());
	Ticket.TicketId = FGuid(3, 9, 13, 1);
	Ticket.WorldInstanceId = Descriptor.WorldInstanceId;
	Ticket.Generation = Descriptor.Generation;
	Ticket.StartupChunk = FIntVector(-11, 5, -2);
	Ticket.Revision = 7;
	Ticket.Probe.LogicalStart = FVector(-500.0, 1500.0, 1900.0);
	TestTrue(TEXT("A ticket with all identities and a valid probe is valid"), Ticket.IsValid());
	TestTrue(TEXT("World and full generation must match"), Ticket.Matches(Descriptor));

	FVoxelLandSpawnTicket Changed = Ticket;
	Changed.Generation = 0;
	TestFalse(TEXT("Generation zero is invalid"), Changed.IsValid());
	Changed = Ticket;
	--Changed.Generation;
	TestFalse(TEXT("Stale generation cannot match"), Changed.Matches(Descriptor));
	Changed = Ticket;
	Changed.WorldInstanceId = FGuid(1, 2, 3, 4);
	TestFalse(TEXT("A foreign world cannot match even at the same generation"), Changed.Matches(Descriptor));
	Changed.WorldInstanceId.Invalidate();
	TestFalse(TEXT("Missing world identity is invalid"), Changed.IsValid());
	Changed = Ticket;
	Changed.TicketId.Invalidate();
	TestFalse(TEXT("Missing ticket identity is invalid"), Changed.IsValid());
	Changed.TicketId = FGuid(3, 9, 13, 2);
	TestTrue(TEXT("A replacement ticket may reference the same generation"), Changed.Matches(Descriptor));
	TestFalse(TEXT("A replacement ticket is distinct from the previous receipt"), Changed == Ticket);
	Changed = Ticket;
	++Changed.StartupChunk.X;
	TestFalse(TEXT("Receipt equality includes the signed startup coordinate"), Changed == Ticket);
	Changed = Ticket;
	Changed.Revision = 0;
	TestFalse(TEXT("Revision zero is invalid"), Changed.Matches(Descriptor));
	Changed.Revision = Ticket.Revision + 1;
	TestFalse(TEXT("Receipt equality includes the revision"), Changed == Ticket);
	Changed = Ticket;
	Changed.Probe.DepthCm = 0.0;
	TestFalse(TEXT("An invalid probe cannot match a descriptor"), Changed.Matches(Descriptor));
	Changed.Probe.DepthCm = Ticket.Probe.DepthCm + 1.0;
	TestFalse(TEXT("Receipt equality includes the logical probe"), Changed == Ticket);
	return true;
}

#endif
