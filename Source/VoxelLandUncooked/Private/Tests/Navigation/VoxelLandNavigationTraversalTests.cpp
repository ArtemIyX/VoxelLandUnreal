#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Data/Navigation/VoxelLandNavigationTraversalCandidate.h"
#include "Data/Navigation/VoxelLandNavigationTraversalSettings.h"
#include "Generation/Navigation/VoxelLandNavigationTileExtractor.h"
#include "Generation/Navigation/VoxelLandNavigationTraversal.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationTraversalTest, "VoxelLand.Navigation.Traversal",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

class FVoxelLandTraversalFixture final
{
public:
	static constexpr int32 TileSize = 32;
	static constexpr int32 Border = 4;
	static constexpr int32 BaseVoxelCm = 20;
	static constexpr int32 Wall = TileSize;
	static constexpr int32 Rise = 5;
	static constexpr int32 Q = FVoxelLandNavigationTileLayout::QuantizationUnitsPerCell;

	static bool IsCancelled() { return false; }

	static void AddFlat(FVoxelLandNavigationTileGeometry& Geometry, int32 MinX, int32 MaxX, int32 Height)
	{
		const int32 First = Geometry.VerticesQ.Num();
		const int32 MinY = -Border;
		const int32 MaxY = TileSize + Border;
		Geometry.VerticesQ.Emplace(MinX * Q, MinY * Q, Height * Q);
		Geometry.VerticesQ.Emplace(MaxX * Q, MinY * Q, Height * Q);
		Geometry.VerticesQ.Emplace(MaxX * Q, MaxY * Q, Height * Q);
		Geometry.VerticesQ.Emplace(MinX * Q, MaxY * Q, Height * Q);
		Geometry.Indices.Append(
			{uint32(First), uint32(First + 1), uint32(First + 2), uint32(First), uint32(First + 2), uint32(First + 3)});
	}

	static FVoxelLandNavigationTileGeometry BuildTile(int32 Tile, int32 Ledge = Wall)
	{
		FVoxelLandNavigationTileGeometry Geometry;
		const int32 Origin = Tile * TileSize;
		FVoxelLandNavigationTileRequest Request;
		Request.Tile = FIntPoint(Tile, 0);
		Request.GenerationFingerprint = 2;
		Request.BorderCells = Border;
		Request.TileSizeCells = TileSize;
		Request.MinZ = 0;
		Request.MaxZ = 10;
		if (FVoxelLandNavigationTileExtractor::Resolve(Request, BaseVoxelCm, Geometry.Layout).Status
			!= EVoxelLandNavigationTileStatus::Ready)
		{
			return {};
		}
		AddFlat(Geometry, -Border, Ledge - Origin, Rise);
		AddFlat(Geometry, Ledge - Origin, TileSize + Border, 0);
		Geometry.CoreIndexCount = Geometry.Indices.Num();
		return Geometry;
	}
};

struct FVoxelLandTraversalCancellationProbe
{
	int32 Polls = 0;
	int32 CancelAfter = 0;

	bool operator()() { return ++Polls == CancelAfter; }
};

bool FVoxelLandNavigationTraversalTest::RunTest(const FString& Parameters)
{
	using EStatus = EVoxelLandNavigationTileStatus;
	using EType = EVoxelLandNavigationTraversalType;
	const FVoxelLandNavigationTileGeometry Left = FVoxelLandTraversalFixture::BuildTile(0);
	const FVoxelLandNavigationTileGeometry Right = FVoxelLandTraversalFixture::BuildTile(1);
	const FVoxelLandNavigationTraversalSettings Settings;
	TArray<FVoxelLandNavigationTraversalCandidate> LeftLinks;
	TArray<FVoxelLandNavigationTraversalCandidate> RightLinks;
	TestTrue(TEXT("Cross-boundary ledge has directional candidates"),
		FVoxelLandNavigationTraversal::Collect(Left, Settings, LeftLinks, FVoxelLandTraversalFixture::IsCancelled)
				== EStatus::Ready
			&& LeftLinks.Num() == 32);
	TestTrue(TEXT("Adjacent border does not duplicate candidate"),
		FVoxelLandNavigationTraversal::Collect(Right, Settings, RightLinks, FVoxelLandTraversalFixture::IsCancelled)
				== EStatus::ReadyEmpty
			&& RightLinks.IsEmpty());
	if (!LeftLinks.IsEmpty())
	{
		TestTrue(TEXT("Candidate endpoints distinguish direction"),
			LeftLinks[0].Type == EType::Drop && LeftLinks[0].StartCm.Z - LeftLinks[0].EndCm.Z == 100.0
				&& LeftLinks[1].Type == EType::Climb && LeftLinks[1].Id != LeftLinks[0].Id);
	}
	TArray<FVoxelLandNavigationTraversalCandidate> Repeat;
	TestTrue(TEXT("Candidate collection can be repeated"),
		FVoxelLandNavigationTraversal::Collect(Left, Settings, Repeat, FVoxelLandTraversalFixture::IsCancelled)
				== EStatus::Ready
			&& Repeat.Num() == LeftLinks.Num());
	for (int32 Index = 0; Index < FMath::Min(Repeat.Num(), LeftLinks.Num()); ++Index)
	{
		TestEqual(TEXT("Stable candidate identity"), Repeat[Index].Id, LeftLinks[Index].Id);
	}

	FVoxelLandNavigationTraversalSettings Limited = Settings;
	Limited.MaxCandidates = 2;
	TestTrue(TEXT("Capacity refusal keeps previous output"),
		FVoxelLandNavigationTraversal::Collect(Left, Limited, Repeat, FVoxelLandTraversalFixture::IsCancelled)
				== EStatus::BudgetRefused
			&& Repeat.Num() == LeftLinks.Num());

	FVoxelLandTraversalCancellationProbe CountPolls;
	TArray<FVoxelLandNavigationTraversalCandidate> Counted;
	TestTrue(TEXT("Count the publication gates"),
		FVoxelLandNavigationTraversal::Collect(Left, Settings, Counted, CountPolls) == EStatus::Ready);
	FVoxelLandTraversalCancellationProbe CancelAtPublication{0, CountPolls.Polls};
	TestTrue(TEXT("Final cancellation preserves candidate output"),
		FVoxelLandNavigationTraversal::Collect(Left, Settings, Repeat, CancelAtPublication) == EStatus::Cancelled
			&& Repeat.Num() == LeftLinks.Num());
	FVoxelLandNavigationTileGeometry Malformed = Left;
	Malformed.Layout.OriginLattice.X = MAX_int64;
	TestTrue(TEXT("Malformed layout is rejected before coordinate math"),
		FVoxelLandNavigationTraversal::Collect(Malformed, Settings, Repeat, FVoxelLandTraversalFixture::IsCancelled)
				== EStatus::Failed
			&& Repeat.Num() == LeftLinks.Num());
	const FVoxelLandNavigationTileGeometry Negative = FVoxelLandTraversalFixture::BuildTile(-1, 0);
	TArray<FVoxelLandNavigationTraversalCandidate> NegativeLinks;
	TestTrue(TEXT("Negative tile owns its crossing at the world origin"),
		FVoxelLandNavigationTraversal::Collect(
			Negative, Settings, NegativeLinks, FVoxelLandTraversalFixture::IsCancelled)
				== EStatus::Ready
			&& NegativeLinks.Num() == LeftLinks.Num() && !NegativeLinks.IsEmpty() && NegativeLinks[0].StartCm.X < 0.0
			&& NegativeLinks[0].EndCm.X > 0.0);
	return true;
}

#endif
