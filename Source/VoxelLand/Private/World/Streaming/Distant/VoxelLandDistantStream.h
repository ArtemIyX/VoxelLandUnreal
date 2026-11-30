#pragma once

#include "VoxelLandDistantPlanSettings.h"
#include "VoxelLandDistantStreamCacheEntry.h"
#include "Async/Future.h"

class FVoxelLandDistantStreamJob;
class FVoxelLandGenerator;
class FVoxelLandM4HeightGrid;
class IVoxelLandDistantTileSink;
struct FVoxelLandMaterialAppearance;

class FVoxelLandDistantStream final
{
public:
	FVoxelLandDistantStream(const FVoxelLandDistantPlanSettings& InSettings,
		const TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe>& InGenerator);
	~FVoxelLandDistantStream();

	void SetSink(TSharedPtr<IVoxelLandDistantTileSink> InSink);
	void SetAppearance(const TSharedPtr<const FVoxelLandMaterialAppearance, ESPMode::ThreadSafe>& InAppearance);
	void UpdateView(const FVector& LogicalView);
	void Advance();

private:
	static constexpr int32 MaxCacheEntries = FVoxelLandDistantPlanSettings::MaxTiles * 2;
	static constexpr int64 MaxCpuBytes = 64ll * 1024 * 1024;
	static constexpr int64 ReservedJobBytes = 1024 * 1024;
	static constexpr int64 MaxStageBytesPerFrame = 256 * 1024;
	static constexpr int32 MaxStagesPerFrame = 2;

	void StageReady();
	void TryPublish();
	void Dispatch();
	void AcceptCompletion();
	void RecordTileFailure(const FVoxelLandDistantTileRequest& Request, const FString& Message);
	bool MakeCacheRoom();
	void RetireUnwantedStage();
	void ClearStage();
	void InvalidateDemand();
	const uint64* FindPage(const FVoxelLandDistantTileRequest& Request) const;
	void TraceUsage() const;

	FVoxelLandDistantPlanSettings Settings;
	TSharedPtr<const FVoxelLandGenerator, ESPMode::ThreadSafe> Generator;
	TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe> FiniteGrid;
	TSharedPtr<const FVoxelLandMaterialAppearance, ESPMode::ThreadSafe> AppearanceSource;
	TSharedPtr<const FVoxelLandMaterialAppearance, ESPMode::ThreadSafe> DefaultAppearance;
	TSharedPtr<IVoxelLandDistantTileSink> Sink;
	TOptional<FInt64Point> LastAnchorCm;
	TArray<FVoxelLandDistantTileRequest> Desired;
	TSet<FVoxelLandDistantTileRequest> Wanted;
	TMap<FVoxelLandDistantTileRequest, FVoxelLandDistantStreamCacheEntry> Cache;
	TMap<FVoxelLandDistantTileRequest, uint64> Staged;
	TMap<FVoxelLandDistantTileRequest, uint64> Published;
	TSharedPtr<FVoxelLandDistantStreamJob, ESPMode::ThreadSafe> Job;
	TFuture<void> Future;

	uint64 AppearanceRevision = 0;
	uint64 PublishedAppearanceRevision = 0;
	uint64 NextPage = 0;
	uint64 Touch = 0;
	int64 CacheBytes = 0;
	int64 TerminalFailures = 0;
	int32 PublishedMissingTiles = 0;
	bool bHasPlan = false;
	bool bNeedsPublication = false;
};
