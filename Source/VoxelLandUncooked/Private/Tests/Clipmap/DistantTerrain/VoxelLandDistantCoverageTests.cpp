#include "Generation/DistantTerrain/VoxelLandDistantCoverage.h"

#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoverageInput.h"
#include "Data/Clipmap/DistantTerrain/VoxelLandDistantCoveragePage.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantCoverageTest, "VoxelLand.DistantTerrain.Coverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDistantCoverageTest::RunTest(const FString& Parameters)
{
	constexpr int32 Axis = 11;
	constexpr int32 Count = Axis * Axis;
	constexpr int32 Center = 5 + Axis * 5;
	TArray<uint8> Foreground;
	Foreground.Init(1, Count);
	TArray<uint8> Distant;
	Distant.Init(1, Count);
	FVoxelLandDistantCoverageInput Input;
	Input.Size = FIntPoint(Axis, Axis);
	Input.CellSizeCm = 100;
	Input.FadeWidthCm = 400;
	Input.Foreground = Foreground;
	Input.Distant = Distant;

	FVoxelLandDistantCoveragePage Page;
	if (!TestTrue(TEXT("Build the shared coverage page"), FVoxelLandDistantCoverage::Build(Input, Page)))
	{
		return false;
	}

	const int32 MiddleRow = Axis * 5;
	TestTrue(TEXT("Opacity increases toward the covered interior"),
		Page.Cells[MiddleRow].R < Page.Cells[MiddleRow + 1].R
			&& Page.Cells[MiddleRow + 1].R < Page.Cells[MiddleRow + 2].R
			&& Page.Cells[MiddleRow + 2].R < Page.Cells[Center].R);
	TestEqual(TEXT("Interior foreground is opaque"), Page.Cells[Center].R, MAX_uint8);
	TestTrue(TEXT("The far draw may be removed under an opaque interior cell"),
		FVoxelLandDistantCoverage::IsOpaqueForeground(Page, FIntRect(5, 5, 6, 6)));
	TestFalse(TEXT("A tile intersecting the fade remains drawable"),
		FVoxelLandDistantCoverage::IsOpaqueForeground(Page, FIntRect(0, 5, 6, 6)));

	for (const FColor& Cell : Page.Cells)
	{
		if (!TestEqual(TEXT("Both drawable surfaces use complementary thresholds"), int32(Cell.R) + int32(Cell.G),
				int32(MAX_uint8)))
		{
			return false;
		}
	}

	Foreground[Center] = 0;
	Distant[Center + 1] = 0;
	Distant[0] = 0;
	Foreground[0] = 0;
	if (!TestTrue(TEXT("Rebuild with delayed resources and a foreground hole"),
			FVoxelLandDistantCoverage::Build(Input, Page)))
	{
		return false;
	}
	TestEqual(
		TEXT("A foreground hole keeps the distant layer fully visible"), Page.Cells[Center], FColor(255, 255, 0, 255));
	TestEqual(
		TEXT("Missing distant page keeps available foreground opaque"), Page.Cells[Center + 1], FColor(255, 0, 255, 0));
	TestEqual(TEXT("An unproven cell cannot clip foreground while the distant page is missing"), Page.Cells[0],
		FColor(255, 0, 0, 0));
	TestFalse(TEXT("A whole-tile cull must preserve the foreground hole"),
		FVoxelLandDistantCoverage::IsOpaqueForeground(Page, FIntRect(4, 4, 6, 6)));
	TestFalse(TEXT("Out-of-page regions cannot prove full coverage"),
		FVoxelLandDistantCoverage::IsOpaqueForeground(Page, FIntRect(-1, 0, 4, 4)));

	Foreground[Center] = 1;
	Distant[Center + 1] = 1;
	Input.FadeWidthCm = 0;
	if (!TestTrue(TEXT("Zero width allows a hard ownership transition"), FVoxelLandDistantCoverage::Build(Input, Page)))
	{
		return false;
	}
	TestEqual(TEXT("Hard handoff gives drawable foreground priority"), Page.Cells[Center], FColor(255, 0, 255, 255));
	Input.Size.X = FVoxelLandDistantCoverage::MaxAxis + 1;
	TestFalse(TEXT("Invalid dimensions reject the transaction"), FVoxelLandDistantCoverage::Build(Input, Page));
	TestEqual(TEXT("Invalid input leaves the prior page intact"), Page.Size, FIntPoint(Axis, Axis));
	return true;
}
