#pragma once

#include "World/Streaming/Distant/VoxelLandDistantTileSink.h"
#include "VoxelLandDistantCoverageJob.h"
#include "VoxelLandDistantRenderPage.h"
#include "Tasks/Task.h"

class AVoxelLandWorld;

class FVoxelLandDistantRenderSink final : public IVoxelLandDistantTileSink
{
public:
	FVoxelLandDistantRenderSink(AVoxelLandWorld& World, UMaterialInterface& InMaster);
	virtual ~FVoxelLandDistantRenderSink() override;

	[[nodiscard]] virtual bool Stage(uint64 Page, const FVoxelLandDistantTileGeometry::FPtr& Geometry,
		const FVoxelLandDistantTileAppearance::FPtr& Appearance) override;
	[[nodiscard]] virtual bool Publish(TConstArrayView<uint64> Pages) override;
	virtual void Retire(uint64 Page) override;
	virtual void Reset() override;

	void BindForeground(UMaterialInterface* Blend, UMaterialInterface* Single);
	void InvalidateCoverage();
	void AdvanceCoverage();
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	void DrawDiagnostics(const FVector& LogicalView);
#endif
	[[nodiscard]] bool NeedsCoverage() const;
	[[nodiscard]] FString Describe(const FVector2D& View, double RadiusCm) const;
	void SubmitCoverage(FVoxelLandDistantCoverageJob&& Job);

private:
	static constexpr int64 MaxPageBytes = 32 * 1024 * 1024;
	static constexpr int32 MaxPages = 1024;

	void CollectRetired();
	[[nodiscard]] bool BindMask(UMaterialInterface* Material) const;

	TWeakObjectPtr<AVoxelLandWorld> Owner;
	TStrongObjectPtr<UMaterialInterface> Master;
	TMap<uint64, FVoxelLandDistantRenderPage> Staged;
	TArray<FVoxelLandDistantRenderPage> Retired;
	TSet<uint64> Visible;
	TStrongObjectPtr<UTexture2D> CoverageTexture;
	TSharedRef<TAtomic<uint64>, ESPMode::ThreadSafe> CoverageTicket =
		MakeShared<TAtomic<uint64>, ESPMode::ThreadSafe>(1);
	TOptional<UE::Tasks::TTask<FVoxelLandDistantCoverageSnapshot::FPtr>> CoverageTask;
	TOptional<FIntVector> LastWorldOrigin;
	uint64 LastCoverageRequest = 0;
	uint64 LastAppliedCoverage = 0;
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	FVoxelLandDistantCoverageSnapshot::FPtr DebugCoverage;
	double NextDebugDrawSeconds = 0.0;
#endif
	bool bCanFadeForeground = false;
	int64 UsedBytes = 0;
};
