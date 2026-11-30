#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "VoxelLandRecastProfile.h"
#include "VoxelLandRecastSurface.h"
#include "VoxelLandRecastTileProduct.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandRecastProfileTest, "VoxelLand.Navigation.Recast.Profiles",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

static FVoxelLandNavigationTileGeometry MakeProbeGeometry(int32 TileX, double CorridorWidth)
{
	constexpr int32 Cells = 32;
	constexpr int32 Pad = 9;
	constexpr int32 VoxelSize = 20;
	constexpr int32 Width = Cells * VoxelSize;
	constexpr int32 Border = Pad * VoxelSize;
	const double Low = Width / 2.0 - CorridorWidth / 2;
	const double High = Width / 2.0 + CorridorWidth / 2;
	const FVector3d Positions[] = {
		{-Border, Low, 80}, {Width + Border, Low, 80}, {Width + Border, High, 80}, {-Border, High, 80}};
	FVoxelLandNavigationTileGeometry Geometry;
	FVoxelLandNavigationTileLayout& Layout = Geometry.Layout;
	Layout.Request.Tile = FIntPoint(TileX, 0);
	Layout.Request.TileSizeCells = Cells;
	Layout.Request.BorderCells = Pad;
	Layout.Request.MinZ = -4;
	Layout.Request.MaxZ = 20;
	Layout.Request.GenerationFingerprint = 1;
	Layout.BaseVoxelSizeCm = VoxelSize;
	Layout.OriginLattice = FInt64Vector(TileX * Cells, 0, -4);
	Layout.NominalCoreBounds = {Layout.OriginLattice, FInt64Vector((TileX + 1) * Cells, Cells, 20)};
	const double Quantize = double(Layout.QuantizationUnitsPerCell) / VoxelSize;
	for (const FVector3d& Position : Positions)
	{
		Geometry.VerticesQ.Emplace(FMath::RoundToInt(Position.X * Quantize), FMath::RoundToInt(Position.Y * Quantize),
			FMath::RoundToInt(Position.Z * Quantize));
	}
	Geometry.Indices = {0, 1, 2, 0, 2, 3};
	Geometry.CoreIndexCount = Geometry.Indices.Num();
	return Geometry;
}

static bool InstallProbeTile(
	FVoxelLandRecastSurface& Surface, const FVoxelLandRecastProfile& Profile, int32 TileX, double CorridorWidth)
{
	const FVoxelLandNavigationTileGeometry Geometry = MakeProbeGeometry(TileX, CorridorWidth);
	FVoxelLandRecastTileProduct Product;
	return FVoxelLandRecastSurface::BuildTile(Geometry, Profile, Product) && Surface.InstallTile(Product);
}

bool FVoxelLandRecastProfileTest::RunTest(const FString& Parameters)
{
	FVoxelLandRecastProfile Small;
	FVoxelLandRecastProfile Large;
	Large.RadiusCm = 90;
	FVoxelLandRecastSurface SmallSurface;
	FVoxelLandRecastSurface LargeSurface;
	const FVoxelLandNavigationTileGeometry Geometry = MakeProbeGeometry(0, 150);
	if (!TestTrue(TEXT("Initialize small profile"), SmallSurface.Initialize(Small, Geometry.Layout, 4))
		|| !TestTrue(TEXT("Initialize large profile"), LargeSurface.Initialize(Large, Geometry.Layout, 4)))
	{
		return false;
	}
	for (int32 TileIndex = 0; TileIndex < 2; ++TileIndex)
	{
		TestTrue(TEXT("Small tile completes"), InstallProbeTile(SmallSurface, Small, TileIndex, 150));
		TestTrue(TEXT("Large tile completes empty"), InstallProbeTile(LargeSurface, Large, TileIndex, 150));
	}
	const FVector3d Start(160, 320, 0);
	const FVector3d Goal(1100, 320, 0);
	const FVector3d Projection(30, 30, 80);
	TArray<FVector3d> Path;
	TestTrue(TEXT("Small agent crosses tile boundary"), SmallSurface.FindPath(Start, Goal, Projection, Path));
	TestFalse(TEXT("Large agent cannot fit"), LargeSurface.FindPath(Start, Goal, Projection, Path));
	SmallSurface.RemoveTile({1, 0});
	TestFalse(TEXT("Retired tile cannot be crossed"), SmallSurface.FindPath(Start, Goal, Projection, Path));
	TestTrue(TEXT("Install replacement"), InstallProbeTile(SmallSurface, Small, 1, 150));
	TestTrue(TEXT("Reinstalled tile can be crossed"), SmallSurface.FindPath(Start, Goal, Projection, Path));

	FVoxelLandNavigationTileGeometry Limited = MakeProbeGeometry(0, 150);
	Limited.Layout.Request.Domain = FVoxelLandNavigationLatticeBounds{FInt64Vector(0, 0, -4), FInt64Vector(32, 32, 20)};
	FVoxelLandRecastSurface Restricted;
	TestTrue(TEXT("Initialize a restricted zone"), Restricted.Initialize(Small, Limited.Layout, 4));
	TestFalse(TEXT("Reject same-generation tile from a different zone"), InstallProbeTile(Restricted, Small, 0, 150));

	Limited.Layout.Request.MaxZ = 5;
	Limited.Layout.NominalCoreBounds.Max.Z = 5;
	FVoxelLandRecastTileProduct LowCeiling;
	TestTrue(TEXT("Incomplete head clearance completes with no walkable tile"),
		FVoxelLandRecastSurface::BuildTile(Limited, Small, LowCeiling) && LowCeiling.IsReady()
			&& LowCeiling.GetTileBytes() == 0);
	return true;
}
#endif
