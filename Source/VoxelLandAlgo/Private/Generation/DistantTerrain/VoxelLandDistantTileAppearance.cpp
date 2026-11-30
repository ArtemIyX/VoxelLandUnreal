#include "Generation/DistantTerrain/VoxelLandDistantTileBuilder.h"
#include "Data/Meshing/VoxelLandMaterialAppearance.h"
#include "Data/Meshing/VoxelLandMeshVertex.h"
#include "Generation/Meshing/VoxelLandMaterialClassifier.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

class FVoxelLandDistantAppearanceBuild final
{
public:
	FVoxelLandDistantAppearanceBuild(
		const FVoxelLandDistantTileGeometry& InGeometry, const FVoxelLandMaterialAppearance& InAppearance)
		: Geometry(InGeometry)
		, Appearance(InAppearance)
		, bHasSlope(FVoxelLandMaterialClassifier::HasSlopeRules(InAppearance))
	{
	}

	[[nodiscard]] static bool IsValid(const FVoxelLandDistantTileGeometry& Tile)
	{
		constexpr int32 MaxPageAxis =
			FVoxelLandDistantTileRequest::CellsPerAxis + 1 + 2 * FVoxelLandDistantTileGeometry::HaloWidth;
		constexpr int32 MaxRim = 4 * FVoxelLandDistantTileRequest::CellsPerAxis;
		if (Tile.Version != FVoxelLandDistantTileGeometry::CurrentVersion || Tile.GetCoreWidth() < 2
			|| Tile.GetCoreHeight() < 2 || Tile.AxisX.Num() > MaxPageAxis || Tile.AxisY.Num() > MaxPageAxis
			|| Tile.Rim.Num() > MaxRim)
		{
			return false;
		}
		const int32 PageCount = Tile.AxisX.Num() * Tile.AxisY.Num();
		return Tile.HeightsQ8.Num() == PageCount && Tile.EncodedHeights.Num() == PageCount
			&& Tile.Normals.Num() == PageCount;
	}

	[[nodiscard]] FVoxelLandError Run(FVoxelLandDistantTileAppearance& Out, TFunctionRef<bool()> IsCancelled) const
	{
		if (const FVoxelLandError Error = BuildPage(Out.Page, IsCancelled))
		{
			return Error;
		}
		Out.Rim.Reserve(Geometry.Rim.Num());
		for (const FVoxelLandDistantTileRimSample& Rim : Geometry.Rim)
		{
			if (const FVoxelLandError Error = AddSample(Rim.PointCm, Rim.HeightQ8, Rim.Normal, Out.Rim, IsCancelled))
			{
				return Error;
			}
		}
		if (IsCancelled())
		{
			return Cancelled();
		}
		return {};
	}

private:
	static constexpr int32 PollInterval = 64;

	[[nodiscard]] FVoxelLandError BuildPage(
		TArray<FVoxelLandMaterialBlend>& Out, TFunctionRef<bool()> IsCancelled) const
	{
		const int32 Width = Geometry.AxisX.Num();
		Out.Reserve(Geometry.HeightsQ8.Num());
		for (int32 Index = 0; Index < Geometry.HeightsQ8.Num(); ++Index)
		{
			const FInt64Point Point(Geometry.AxisX[Index % Width], Geometry.AxisY[Index / Width]);
			if (const FVoxelLandError Error =
					AddSample(Point, Geometry.HeightsQ8[Index], Geometry.Normals[Index], Out, IsCancelled))
			{
				return Error;
			}
		}
		return {};
	}

	[[nodiscard]] FVoxelLandError AddSample(const FInt64Point& Point, int32 HeightQ8, const FVector3f& Normal,
		TArray<FVoxelLandMaterialBlend>& Out, TFunctionRef<bool()> IsCancelled) const
	{
		if (Out.Num() % PollInterval == 0 && IsCancelled())
		{
			return Cancelled();
		}
		FVoxelLandMeshVertex Vertex;
		Vertex.Normal = Normal;
		const FVector3d Position(static_cast<double>(Point.X), static_cast<double>(Point.Y),
			HeightQ8 / FVoxelLandDistantHeightEncoding::Q8PerCm);
		const FVoxelLandMaterialCandidates Candidates =
			FVoxelLandMaterialClassifier::Sample(Vertex, Appearance, Position, bHasSlope);
		if (Candidates.Count == 0)
		{
			return {EVoxelLandErrorCode::InvalidMathDomain, TEXT("Distant terrain material could not be sampled.")};
		}
		FVoxelLandMaterialBlend& Blend = Out.AddDefaulted_GetRef();
		for (int32 Layer = 0; Layer < Candidates.Count; ++Layer)
		{
			Blend.Slots[Layer] = Candidates.Slots[Layer];
			Blend.Weights[Layer] = Candidates.Weights[Layer];
		}
		return {};
	}

	[[nodiscard]] static FVoxelLandError Cancelled()
	{
		return {EVoxelLandErrorCode::Cancelled, TEXT("Distant terrain appearance generation cancelled.")};
	}

	const FVoxelLandDistantTileGeometry& Geometry;
	const FVoxelLandMaterialAppearance& Appearance;
	const bool bHasSlope;
};

FVoxelLandError FVoxelLandDistantTileBuilder::BuildAppearance(const FVoxelLandDistantTileGeometry::FPtr& Geometry,
	const FVoxelLandMaterialAppearance& Appearance, const uint64 AppearanceRevision,
	FVoxelLandDistantTileAppearance::FPtr& Out, TFunctionRef<bool()> IsCancelled)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_DistantTileAppearance);
	if (!Geometry || !FVoxelLandDistantAppearanceBuild::IsValid(*Geometry)
		|| !FVoxelLandMaterialClassifier::IsValid(Appearance))
	{
		return {EVoxelLandErrorCode::InvalidParameter, TEXT("Distant terrain geometry or appearance is invalid.")};
	}
	const TSharedRef<FVoxelLandDistantTileAppearance, ESPMode::ThreadSafe> Tile =
		MakeShared<FVoxelLandDistantTileAppearance, ESPMode::ThreadSafe>();
	Tile->Geometry = Geometry;
	Tile->AppearanceRevision = AppearanceRevision;
	Tile->MacroColors = Appearance.DistantMacroColors;
	if (const FVoxelLandError Error = FVoxelLandDistantAppearanceBuild(*Geometry, Appearance).Run(*Tile, IsCancelled))
	{
		return Error;
	}
	Out = Tile;
	return {};
}
