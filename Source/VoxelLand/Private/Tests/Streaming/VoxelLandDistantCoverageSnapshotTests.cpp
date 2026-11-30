#include "World/Streaming/Distant/VoxelLandDistantCoverageSnapshotBuilder.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Meshing/VoxelLandMeshData.h"
#include "World/Streaming/Distant/VoxelLandDistantCoverageRequest.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantCoverageSnapshotTest, "VoxelLand.M17.Distant.CoverageSnapshot",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandDistantCoverageSnapshotTest::RunTest(const FString& Parameters)
{
	constexpr int32 Step = 1600;
	constexpr int64 Start = -6 * Step;
	constexpr float MeshStep = static_cast<float>(Step);
	constexpr double Origin = static_cast<double>(Start);
	TSharedRef<FVoxelLandMeshData, ESPMode::ThreadSafe> Mesh = MakeShared<FVoxelLandMeshData, ESPMode::ThreadSafe>();
	Mesh->Vertices.SetNum(4);
	Mesh->Vertices[0].Position = FVector3f(0, 0, 0);
	Mesh->Vertices[1].Position = FVector3f(3 * MeshStep, 0, 0);
	Mesh->Vertices[2].Position = FVector3f(3 * MeshStep, MeshStep, 0);
	Mesh->Vertices[3].Position = FVector3f(0, MeshStep, 0);
	Mesh->Bounds = FBox3f(FVector3f(0, 0, 0), FVector3f(3 * MeshStep, MeshStep, 0));
	Mesh->Indices = {0, 1, 2, 0, 2, 3};

	TSharedRef<FVoxelLandMeshData, ESPMode::ThreadSafe> Capped = MakeShared<FVoxelLandMeshData, ESPMode::ThreadSafe>();
	Capped->Bounds = Mesh->Bounds;
	Capped->Vertices = Mesh->Vertices;
	Capped->Indices.SetNumZeroed(3 * (32768 + 1));

	const FVoxelLandDistantCoverageDraw Foreground[] = {
		{FVector2D(Origin, Origin), Mesh}, {FVector2D(Origin, Origin), Capped}};
	const FInt64Rect Ready[] = {FInt64Rect(Start, Start, Start + Step, Start + Step),
		FInt64Rect(Start + Step, Start, Start + Step + Step / 2, Start + Step),
		FInt64Rect(Start + Step + Step / 2, Start, Start + 2 * Step, Start + Step),
		FInt64Rect(Start + 3 * Step, Start, Start + 4 * Step, Start + Step)};

	FVoxelLandDistantCoverageRequest Request;
	Request.ForegroundDraws = MakeArrayView(Foreground);
	Request.ReadyDistantPages = MakeArrayView(Ready);
	Request.LogicalViewCm = FVector2D(Origin * 0.5, Origin * 0.5);
	Request.NearRadiusCm = 2 * Step;
	Request.CoarseGuardCm = Step;
	Request.FadeWidthCm = 0;
	Request.Ticket = 41;
	FVoxelLandDistantCoverageSnapshot::FPtr Snapshot;
	if (!TestTrue(TEXT("Build immutable coverage"),
			FVoxelLandDistantCoverageSnapshotBuilder::Build(Request, Snapshot, [] { return false; })))
	{
		return false;
	}

	TestTrue(TEXT("Frame snaps to the signed cell lattice"),
		Snapshot->Frame.LogicalOriginCm == FVector2D(Origin, Origin) && Snapshot->Frame.CellSizeCm == Step);
	TestTrue(TEXT("Frame includes near coverage and coarse guard"),
		Snapshot->Frame.Size == FIntPoint(7, 7) && Snapshot->Page.Size == Snapshot->Frame.Size);
	TestEqual(TEXT("Input ticket is retained"), Snapshot->Ticket, uint64{41});
	TestEqual(TEXT("Capped projection leaves the proven draw intact"), Snapshot->UnprovedForegroundDraws, 1);
	TestTrue(TEXT("Cell with both proofs assigns complementary ownership"),
		Snapshot->Page.Cells[0] == FColor(255, 0, 255, 255));
	TestTrue(TEXT("Two separate partial pages do not establish a full-cell ready proof"),
		Snapshot->Page.Cells[1] == FColor(255, 0, 255, 0));
	TestTrue(TEXT("Far-only cell preserves its far draw"), Snapshot->Page.Cells[3] == FColor(255, 255, 0, 255));

	const FVoxelLandDistantCoverageSnapshot::FPtr Original = Snapshot;
	Request.Ticket = 42;
	int32 Polls = 0;
	TestFalse(TEXT("Cancellation observed between draws"),
		FVoxelLandDistantCoverageSnapshotBuilder::Build(Request, Snapshot, [&Polls] { return ++Polls == 3; }));
	TestTrue(TEXT("Cancellation preserves the previous frame and page"), Snapshot == Original);
	return true;
}

#endif
