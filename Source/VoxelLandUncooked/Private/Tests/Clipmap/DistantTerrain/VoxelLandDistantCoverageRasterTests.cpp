#include "Generation/DistantTerrain/VoxelLandDistantCoverageRaster.h"

#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoverageRasterFrame.h"
#include "Data/Meshing/VoxelLandMeshData.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantCoverageRasterTest, "VoxelLand.DistantTerrain.CoverageRaster",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDistantCoverageRasterTest::RunTest(const FString& Parameters)
{
	constexpr float CellSizeCm = 100.0f;
	const FVector2D LogicalOrigin(-20200.0, -10300.0);
	FVoxelLandDistantCoverageRasterFrame Frame;
	Frame.CellSizeCm = static_cast<int32>(CellSizeCm);
	Frame.LogicalOriginCm = LogicalOrigin;
	Frame.Size = FIntPoint(3, 1);

	FVoxelLandMeshData Mesh;
	Mesh.Vertices.SetNum(4);
	Mesh.Vertices[0].Position = FVector3f::ZeroVector;
	Mesh.Vertices[1].Position.X = CellSizeCm;
	Mesh.Vertices[2].Position = FVector3f(CellSizeCm, CellSizeCm, 7.0f);
	Mesh.Vertices[3].Position.Y = CellSizeCm;
	Mesh.Indices = {0, 1, 2, 0, 2, 3};
	TArray<uint8> Cells;
	Cells.Init(0, Frame.Size.X);

	TestTrue(TEXT("Project drawable triangles at negative logical coordinates"),
		FVoxelLandDistantCoverageRaster::Accumulate(Frame, LogicalOrigin, Mesh, Cells));
	TestTrue(TEXT("Project a second drawable that leaves a hole"),
		FVoxelLandDistantCoverageRaster::Accumulate(
			Frame, LogicalOrigin + FVector2D(2.0 * CellSizeCm, 0.0), Mesh, Cells));
	FVoxelLandDistantCoverageRaster::Resolve(Cells);
	TestEqual(TEXT("First footprint"), Cells[0], uint8(1));
	TestEqual(TEXT("Keep the empty cell"), Cells[1], uint8(0));
	TestEqual(TEXT("Second footprint"), Cells[2], uint8(1));

	Cells.Init(0, Frame.Size.X);
	Mesh.Indices.SetNum(3);
	TestTrue(
		TEXT("Project half a cell"), FVoxelLandDistantCoverageRaster::Accumulate(Frame, LogicalOrigin, Mesh, Cells));
	FVoxelLandDistantCoverageRaster::Resolve(Cells);
	TestEqual(TEXT("A partially covered cell cannot obscure distant terrain"), Cells[0], uint8(0));

	Cells.Init(0, Frame.Size.X);
	Mesh.Vertices[0].Position = FVector3f(-100.0f, 140.0f, 0.0f);
	Mesh.Vertices[1].Position = FVector3f(140.0f, -100.0f, 0.0f);
	Mesh.Vertices[2].Position = FVector3f(140.0f, 140.0f, 0.0f);
	TestTrue(TEXT("Project a triangle covering the cell center but leaving an exposed corner"),
		FVoxelLandDistantCoverageRaster::Accumulate(Frame, LogicalOrigin, Mesh, Cells));
	FVoxelLandDistantCoverageRaster::Resolve(Cells);
	TestEqual(TEXT("An intersecting exterior edge prevents a whole-cell proof"), Cells[0], uint8(0));

	Mesh.Indices = {0, 1, 2, 0, 2, 4};
	TestFalse(TEXT("Reject invalid index data prior to altering coverage"),
		FVoxelLandDistantCoverageRaster::Accumulate(Frame, LogicalOrigin, Mesh, Cells));
	TestEqual(TEXT("Invalid draw contributes no coverage"), Cells[0], uint8(0));
	return true;
}
