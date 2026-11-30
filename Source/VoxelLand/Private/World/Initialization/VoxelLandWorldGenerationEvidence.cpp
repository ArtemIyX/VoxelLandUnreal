#include "VoxelLandWorldGenerationEvidence.h"

#include "Data/Program/Serialization/VoxelLandCanonicalWriter.h"
#include "Data/Terrain/Persistence/VoxelLandTerrainIdentityRecord.h"
#include "Data/Terrain/Worlds/VoxelLandTerrainWorldSnapshot.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "World/Terrain/Persistence/VoxelLandWorldIdentity.h"
#include "Hash/xxhash.h"

FVoxelLandGenerationEvidence FVoxelLandWorldGenerationEvidence::CaptureDirect(const FVoxelLandGenerator& Generator)
{
	FVoxelLandGenerationEvidence Result;
	Result.Version = FVoxelLandGenerationEvidence::CurrentVersion;
	Result.TerrainSource = EVoxelLandTerrainSource::DirectDensity;
	Result.WorldExtent =
		Generator.GetDirectDensityBounds().IsSet() ? EVoxelLandWorldExtent::Finite : EVoxelLandWorldExtent::Infinite;
	Result.ProgramFingerprint = Generator.GetProgram().GetFingerprint();
	Result.RecipeFingerprint = Generator.GetDirectDensityIdentity();
	Result.GenerationFingerprint = CaptureFingerprint(Result, Generator);
	return Result;
}

FVoxelLandGenerationEvidence FVoxelLandWorldGenerationEvidence::CaptureHeight(
	const FVoxelLandM4WorldSnapshot& Snapshot, const FVoxelLandGenerator& Generator)
{
	if (!Snapshot.AuthoredHeightOutputId.IsValid())
	{
		return {};
	}
	FVoxelLandGenerationEvidence Result;
	Result.Version = FVoxelLandGenerationEvidence::CurrentVersion;
	Result.WorldExtent = Generator.IsM4Unlimited() ? EVoxelLandWorldExtent::Infinite : EVoxelLandWorldExtent::Finite;
	Result.ProgramFingerprint = Generator.GetProgram().GetFingerprint();
	if (Result.HasPrepass())
	{
		const TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe> Grid = Generator.GetM4HeightGrid();
		if (!Grid || !Grid->GetPrepassHash().IsSet())
		{
			return {};
		}
		Result.PrepassHash = Grid->GetPrepassHash().GetValue();
	}
	FVoxelLandM4IdentityRecord Record;
	VoxelLandM4WorldIdentity::CapturePreparedAuthoredHeight(Snapshot, Generator.GetProgram(), Record, true);
	Result.RecipeFingerprint = uint64(Record.FingerprintBits);
	Result.GenerationFingerprint = CaptureFingerprint(Result, Generator);
	return Result;
}

uint64 FVoxelLandWorldGenerationEvidence::CaptureFingerprint(
	const FVoxelLandGenerationEvidence& Evidence, const FVoxelLandGenerator& Generator)
{
	FCanonicalWriter Writer;
	Writer.U32(Evidence.Version);
	Writer.U8(uint8(Evidence.TerrainSource));
	Writer.U8(uint8(Evidence.WorldExtent));
	const uint64 Values[] = {Evidence.ProgramFingerprint, Evidence.RecipeFingerprint, Evidence.PrepassHash};
	for (const uint64 Value : Values)
	{
		Writer.U32(uint32(Value));
		Writer.U32(uint32(Value >> 32));
	}
	const TConstArrayView<uint8> Stages[] = {
		Generator.GetM6StampIdentity(), Generator.GetM6FilterIdentity(), Generator.GetM6RedistanceIdentity()};
	for (const TConstArrayView<uint8> Stage : Stages)
	{
		Writer.U32(uint32(Stage.Num()));
		if (!Stage.IsEmpty())
		{
			Writer.Bytes.Append(Stage.GetData(), Stage.Num());
		}
	}
	return FXxHash64::HashBuffer(Writer.Bytes.GetData(), Writer.Bytes.Num()).Hash;
}
