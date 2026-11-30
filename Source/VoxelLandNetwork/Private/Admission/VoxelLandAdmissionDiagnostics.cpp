#include "VoxelLandAdmissionDiagnostics.h"

#include "Data/Program/Serialization/VoxelLandCanonicalWriter.h"
#include "Hash/xxhash.h"

UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::Inactive, "VoxelLand.Network.State.Inactive");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::WaitingForDriver, "VoxelLand.Network.State.WaitingForDriver");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::WaitingForDescriptor, "VoxelLand.Network.State.WaitingForDescriptor");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::PreparingTerrain, "VoxelLand.Network.State.PreparingTerrain");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::TerrainPrepared, "VoxelLand.Network.State.TerrainPrepared");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::WaitingForSpawnFootprint, "VoxelLand.Network.State.WaitingForSpawnFootprint");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::SpawnReady, "VoxelLand.Network.State.SpawnReady");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::SpawnActive, "VoxelLand.Network.State.SpawnActive");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::TravelCommitted, "VoxelLand.Network.State.TravelCommitted");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::TravelPreparingDestination, "VoxelLand.Network.State.TravelPreparingDestination");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::TravelDestinationReady, "VoxelLand.Network.State.TravelDestinationReady");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::TravelSourceRecovering, "VoxelLand.Network.State.TravelSourceRecovering");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::TravelSourceRecovered, "VoxelLand.Network.State.TravelSourceRecovered");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::UnsupportedBackend, "VoxelLand.Network.Error.UnsupportedBackend");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::StartupTimedOut, "VoxelLand.Network.Error.StartupTimedOut");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::InvalidRegistry, "VoxelLand.Network.Error.InvalidRegistry");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::UnknownRecipe, "VoxelLand.Network.Error.UnknownRecipe");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::MissingRecipe, "VoxelLand.Network.Error.MissingRecipe");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::TerrainRejected, "VoxelLand.Network.Error.TerrainRejected");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::DuplicateTerrain, "VoxelLand.Network.Error.DuplicateTerrain");
UE_DEFINE_GAMEPLAY_TAG(
	FVoxelLandAdmissionDiagnostics::DescriptorRejected, "VoxelLand.Network.Error.DescriptorRejected");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::TransportFailure, "VoxelLand.Network.Error.TransportFailure");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::SpawnInvalid, "VoxelLand.Network.Error.SpawnInvalid");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::SpawnCapacity, "VoxelLand.Network.Error.SpawnCapacity");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::TravelRejected, "VoxelLand.Network.Error.TravelRejected");
UE_DEFINE_GAMEPLAY_TAG(FVoxelLandAdmissionDiagnostics::TravelFailed, "VoxelLand.Network.Error.TravelFailed");

FVoxelLandAdmissionStatus FVoxelLandAdmissionDiagnostics::Make(
	EVoxelLandAdmissionCode Code, FString Message, const FString& RecipeId, uint32 Detail)
{
	FVoxelLandAdmissionStatus Result;
	Result.Code = Code;
	Result.Tag = GetTag(Code);
	Result.Message = MoveTemp(Message);
	if (uint8(Code) >= uint8(EVoxelLandAdmissionCode::UnsupportedBackend))
	{
		FCanonicalWriter Writer;
		constexpr uint32 FingerprintVersion = 1;
		Writer.U32(FingerprintVersion);
		Writer.U8(uint8(Code));
		Writer.U32(Detail);
		Writer.String(RecipeId);
		Result.Fingerprint = FXxHash64::HashBuffer(Writer.Bytes.GetData(), Writer.Bytes.Num()).Hash;
	}
	return Result;
}

FGameplayTag FVoxelLandAdmissionDiagnostics::GetTag(EVoxelLandAdmissionCode Code)
{
	switch (Code)
	{
		case EVoxelLandAdmissionCode::Inactive:
			return Inactive;
		case EVoxelLandAdmissionCode::WaitingForDriver:
			return WaitingForDriver;
		case EVoxelLandAdmissionCode::WaitingForDescriptor:
			return WaitingForDescriptor;
		case EVoxelLandAdmissionCode::PreparingTerrain:
			return PreparingTerrain;
		case EVoxelLandAdmissionCode::TerrainPrepared:
			return TerrainPrepared;
		case EVoxelLandAdmissionCode::WaitingForSpawnFootprint:
			return WaitingForSpawnFootprint;
		case EVoxelLandAdmissionCode::SpawnReady:
			return SpawnReady;
		case EVoxelLandAdmissionCode::SpawnActive:
			return SpawnActive;
		case EVoxelLandAdmissionCode::TravelCommitted:
			return TravelCommitted;
		case EVoxelLandAdmissionCode::TravelPreparingDestination:
			return TravelPreparingDestination;
		case EVoxelLandAdmissionCode::TravelDestinationReady:
			return TravelDestinationReady;
		case EVoxelLandAdmissionCode::TravelSourceRecovering:
			return TravelSourceRecovering;
		case EVoxelLandAdmissionCode::TravelSourceRecovered:
			return TravelSourceRecovered;
		case EVoxelLandAdmissionCode::UnsupportedBackend:
			return UnsupportedBackend;
		case EVoxelLandAdmissionCode::StartupTimedOut:
			return StartupTimedOut;
		case EVoxelLandAdmissionCode::InvalidRegistry:
			return InvalidRegistry;
		case EVoxelLandAdmissionCode::UnknownRecipe:
			return UnknownRecipe;
		case EVoxelLandAdmissionCode::MissingRecipe:
			return MissingRecipe;
		case EVoxelLandAdmissionCode::TerrainRejected:
			return TerrainRejected;
		case EVoxelLandAdmissionCode::DuplicateTerrain:
			return DuplicateTerrain;
		case EVoxelLandAdmissionCode::DescriptorRejected:
			return DescriptorRejected;
		case EVoxelLandAdmissionCode::TransportFailure:
			return TransportFailure;
		case EVoxelLandAdmissionCode::SpawnInvalid:
			return SpawnInvalid;
		case EVoxelLandAdmissionCode::SpawnCapacity:
			return SpawnCapacity;
		case EVoxelLandAdmissionCode::TravelRejected:
			return TravelRejected;
		case EVoxelLandAdmissionCode::TravelFailed:
			return TravelFailed;
	}
	return {};
}
