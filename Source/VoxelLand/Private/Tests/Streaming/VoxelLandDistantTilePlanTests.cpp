#include "World/Streaming/Distant/VoxelLandDistantTilePlan.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "Math/IntRect.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandDistantTilePlanTest, "VoxelLand.M17.Distant.TilePlan",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

class FVoxelLandDistantTilePlanTestInternals final
{
public:
	static FInt64Rect Bounds(const FVoxelLandDistantTileKey& Key)
	{
		const int64 Span =
			int64{FVoxelLandDistantPlanSettings::BaseSpacingCm} * FVoxelLandDistantTileRequest::CellsPerAxis << Key.Lod;
		const FInt64Point Min = Key.Coordinate * Span;
		return {Min, Min + FInt64Point(Span, Span)};
	}

	static EVoxelLandDistantTileEdge GetSharedEdge(const FInt64Rect& A, const FInt64Rect& B)
	{
		if (A.Min.Y < B.Max.Y && A.Max.Y > B.Min.Y)
		{
			if (A.Min.X == B.Max.X)
			{
				return EVoxelLandDistantTileEdge::NegativeX;
			}
			if (A.Max.X == B.Min.X)
			{
				return EVoxelLandDistantTileEdge::PositiveX;
			}
		}
		if (A.Min.X < B.Max.X && A.Max.X > B.Min.X)
		{
			if (A.Min.Y == B.Max.Y)
			{
				return EVoxelLandDistantTileEdge::NegativeY;
			}
			if (A.Max.Y == B.Min.Y)
			{
				return EVoxelLandDistantTileEdge::PositiveY;
			}
		}
		return EVoxelLandDistantTileEdge::None;
	}
};

bool FVoxelLandDistantTilePlanTest::RunTest(const FString& Parameters)
{
	using FPlan = FVoxelLandDistantTilePlan;
	using FInternals = FVoxelLandDistantTilePlanTestInternals;
	FInt64Point Anchor;
	FInt64Point SameAnchor;
	FInt64Point OtherAnchor;
	if (!TestTrue(TEXT("Negative coordinates snap"), FPlan::TrySnap(FVector(-1.0, -5.0, 0.0), Anchor))
		|| !TestTrue(TEXT("Height and movement within the snap cell keep the same anchor"),
			FPlan::TrySnap(FVector(-600.0, -50.0, 1234.0), SameAnchor) && SameAnchor == Anchor)
		|| !TestTrue(TEXT("Crossing zero changes the X cell"),
			FPlan::TrySnap(FVector(0.0, -5.0, 0.0), OtherAnchor) && Anchor.X < 0 && OtherAnchor.X > 0))
	{
		return false;
	}

	FVoxelLandDistantPlanSettings Settings;
	Settings.RingCount = 4;
	TArray<FVoxelLandDistantTileRequest> Requests;
	TArray<FVoxelLandDistantTileRequest> Repeat;
	if (!TestTrue(TEXT("Four rings fit within the tile cap"), FPlan::Build(Anchor, Settings, nullptr, Requests))
		|| !TestTrue(TEXT("Priority and keys are deterministic"),
			FPlan::Build(SameAnchor, Settings, nullptr, Repeat) && Requests == Repeat))
	{
		return false;
	}

	TSet<uint8> Levels;
	bool bCenterCovered = false;
	bool bOverlaps = false;
	bool bAdjacentLevels = true;
	bool bStitchFlags = true;
	int32 StitchedEdges = 0;
	for (const FVoxelLandDistantTileRequest& A : Requests)
	{
		const FInt64Rect BoundsA = FInternals::Bounds(A.Key);
		Levels.Add(A.Key.Lod);
		bCenterCovered |= A.Key.Lod == 0 && BoundsA.Contains(Anchor);
		for (const FVoxelLandDistantTileRequest& B : Requests)
		{
			if (A.Key == B.Key)
			{
				continue;
			}
			const FInt64Rect BoundsB = FInternals::Bounds(B.Key);
			bOverlaps |= BoundsA.Min.X < BoundsB.Max.X && BoundsA.Max.X > BoundsB.Min.X && BoundsA.Min.Y < BoundsB.Max.Y
					  && BoundsA.Max.Y > BoundsB.Min.Y;
			const EVoxelLandDistantTileEdge Edge = FInternals::GetSharedEdge(BoundsA, BoundsB);
			if (Edge != EVoxelLandDistantTileEdge::None)
			{
				bAdjacentLevels &= FMath::Abs(int32(A.Key.Lod) - B.Key.Lod) <= 1;
				if (A.Key.Lod > B.Key.Lod)
				{
					++StitchedEdges;
					bStitchFlags &= EnumHasAllFlags(A.FinerEdges, Edge);
				}
			}
		}
	}
	TestEqual(TEXT("All requested levels are present"), Levels.Num(), 4);
	TestTrue(TEXT("The finest level covers the center"), bCenterCovered);
	TestFalse(TEXT("No positive-area overlap"), bOverlaps);
	TestTrue(TEXT("Face adjacency is 2:1 or equal spacing"), bAdjacentLevels);
	TestTrue(TEXT("Coarse sides carry their fine edge split flags"), bStitchFlags && StitchedEdges > 0);

	TSharedPtr<const FVoxelLandM4HeightGrid, ESPMode::ThreadSafe> Grid;
	const int32 Heights[] = {0, 0, 0, 0};
	if (!TestTrue(TEXT("Tiny grid straddles two tile boundaries"),
			FVoxelLandM4HeightGrid::Create(-102401, -100, 1, 1, 200, MakeArrayView(Heights), Grid)))
	{
		return false;
	}
	TArray<FVoxelLandDistantTileRequest> Clipped;
	TestTrue(TEXT("Finite plan succeeds"), FPlan::Build(Anchor, Settings, Grid.Get(), Clipped));
	TestEqual(TEXT("Only four tiles with positive finite intersection are requested"), Clipped.Num(), 4);

	Settings.NearRadiusCm = 1500000;
	Settings.FarRadiusCm = 1600000;
	TestFalse(TEXT("Demand exceeding the tile budget fails"), FPlan::Build(Anchor, Settings, nullptr, Requests));
	TestTrue(TEXT("Over-budget failure preserves prior plan"), Requests == Repeat);
	return true;
}

#endif
