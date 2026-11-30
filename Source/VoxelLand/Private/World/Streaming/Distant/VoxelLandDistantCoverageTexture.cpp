#if !UE_SERVER
#include "VoxelLandDistantCoverageTexture.h"

#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoveragePage.h"
#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoverageRasterFrame.h"
#include "Engine/Texture2D.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "TextureResource.h"

TRACE_DECLARE_INT_COUNTER(VoxelLandDistantCoverageUploadBytes, TEXT("VoxelLand/Distant/CoverageUploadBytes"));

class FVoxelLandCoverageTextureUpdate final
{
public:
	FUpdateTextureRegion2D Region;
	TArray<FColor> Pixels;

	static FColor PackWord(const uint32 Word)
	{
		return FColor(Word & 0xffu, (Word >> 8) & 0xffu, (Word >> 16) & 0xffu, Word >> 24);
	}

	static void Enqueue(UTexture2D& Texture, TSharedRef<FVoxelLandCoverageTextureUpdate, ESPMode::ThreadSafe> Payload)
	{
		const uint32 Pitch = Payload->Region.Width * sizeof(FColor);
		TRACE_COUNTER_SET(VoxelLandDistantCoverageUploadBytes, Pitch * Payload->Region.Height);
		Texture.UpdateTextureRegions(0, 1, &Payload->Region, Pitch, sizeof(FColor),
			reinterpret_cast<uint8*>(Payload->Pixels.GetData()),
			[Payload](uint8*, const FUpdateTextureRegion2D*) { static_cast<void>(Payload); });
	}
};

UTexture2D* FVoxelLandDistantCoverageTexture::Create()
{
	check(IsInGameThread());
	UTexture2D* Texture = UTexture2D::CreateTransient(Axis, Axis + 1, PF_B8G8R8A8);
	FTexturePlatformData* Platform = Texture ? Texture->GetPlatformData() : nullptr;
	if (!Platform || Platform->Mips.Num() != 1)
	{
		return nullptr;
	}
	Texture->SRGB = false;
	Texture->NeverStream = true;
	Texture->Filter = TF_Nearest;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	FTexture2DMipMap& Mip = Platform->Mips[0];
	void* Pixels = Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memzero(Pixels, Mip.BulkData.GetBulkDataSize());
	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

void FVoxelLandDistantCoverageTexture::Invalidate(UTexture2D& Texture)
{
	const TSharedRef<FVoxelLandCoverageTextureUpdate, ESPMode::ThreadSafe> Payload =
		MakeShared<FVoxelLandCoverageTextureUpdate, ESPMode::ThreadSafe>();
	Payload->Region = FUpdateTextureRegion2D(2, 0, 0, 0, 1, 1);
	Payload->Pixels.Add(FColor(0, 0, 0, 0));
	FVoxelLandCoverageTextureUpdate::Enqueue(Texture, Payload);
}

bool FVoxelLandDistantCoverageTexture::Upload(UTexture2D& Texture, const FVoxelLandDistantCoverageRasterFrame& Frame,
	const FVoxelLandDistantCoveragePage& Page, const FIntVector& WorldOrigin, const FVector2D LogicalHeightRangeCm)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantCoverageUpload);
	check(IsInGameThread());
	const FVector2D LocalOrigin(
		Frame.LogicalOriginCm.X - double(WorldOrigin.X), Frame.LogicalOriginCm.Y - double(WorldOrigin.Y));
	const FVector2D LocalHeightRange = LogicalHeightRangeCm - FVector2D(double(WorldOrigin.Z));
	if (Frame.Size != Page.Size || Frame.Size.X < 1 || Frame.Size.X > Axis || Frame.Size.Y < 1 || Frame.Size.Y > Axis
		|| Page.Cells.Num() != Frame.Size.X * Frame.Size.Y || Frame.CellSizeCm < 1 || LocalOrigin.ContainsNaN()
		|| LocalHeightRange.ContainsNaN() || LocalHeightRange.X < double(MIN_int32) + 2.0
		|| LocalHeightRange.Y > double(MAX_int32) - 2.0 || LocalHeightRange.Y < LocalHeightRange.X
		|| LocalHeightRange.Y - LocalHeightRange.X > double(1 << 23) || LocalOrigin.X < double(MIN_int32)
		|| LocalOrigin.X > double(MAX_int32) || LocalOrigin.Y < double(MIN_int32) || LocalOrigin.Y > double(MAX_int32))
	{
		return false;
	}

	const TSharedRef<FVoxelLandCoverageTextureUpdate, ESPMode::ThreadSafe> Payload =
		MakeShared<FVoxelLandCoverageTextureUpdate, ESPMode::ThreadSafe>();
	Payload->Region = FUpdateTextureRegion2D(0, 0, 0, 0, Axis, Axis + 1);
	Payload->Pixels.SetNumZeroed(Axis * (Axis + 1));
	Payload->Pixels[0] =
		FVoxelLandCoverageTextureUpdate::PackWord(static_cast<uint32>(FMath::RoundToInt(LocalOrigin.X)));
	Payload->Pixels[1] =
		FVoxelLandCoverageTextureUpdate::PackWord(static_cast<uint32>(FMath::RoundToInt(LocalOrigin.Y)));
	Payload->Pixels[2] = FVoxelLandCoverageTextureUpdate::PackWord(static_cast<uint32>(Frame.CellSizeCm));
	Payload->Pixels[3] =
		FVoxelLandCoverageTextureUpdate::PackWord(static_cast<uint32>(FMath::FloorToInt(LocalHeightRange.X) - 1));
	Payload->Pixels[4] =
		FVoxelLandCoverageTextureUpdate::PackWord(static_cast<uint32>(FMath::CeilToInt(LocalHeightRange.Y) + 1));
	for (int32 Row = 0; Row < Frame.Size.Y; ++Row)
	{
		FMemory::Memcpy(
			&Payload->Pixels[(Row + 1) * Axis], &Page.Cells[Row * Frame.Size.X], Frame.Size.X * sizeof(FColor));
	}
	FVoxelLandCoverageTextureUpdate::Enqueue(Texture, Payload);
	return true;
}
#endif
