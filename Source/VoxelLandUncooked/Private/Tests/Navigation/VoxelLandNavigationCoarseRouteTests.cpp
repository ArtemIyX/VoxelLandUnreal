#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Navigation/VoxelLandNavigationCoarseEdge.h"
#include "Data/Navigation/VoxelLandNavigationCoarseNode.h"
#include "Data/Navigation/VoxelLandNavigationRoute.h"
#include "Data/Navigation/VoxelLandNavigationRouteRequest.h"
#include "Generation/Navigation/VoxelLandNavigationCoarseRouter.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationCoarseRouteTest, "VoxelLand.Navigation.CoarseRoute",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

class FVoxelLandCoarseRouteFixture final
{
public:
	static TOptional<double> RoadCost(const FVoxelLandNavigationCoarseEdge& Edge)
	{
		return Edge.From.Y == 1 && Edge.To.Y == 1 ? 0.1 * Edge.BaseCost : Edge.BaseCost;
	}

	static TOptional<double> InvalidCost(const FVoxelLandNavigationCoarseEdge& Edge) { return -Edge.BaseCost; }

	static TMap<FIntPoint, FVoxelLandNavigationCoarseNode> BuildNodes(const FIntRect& Rect)
	{
		TMap<FIntPoint, FVoxelLandNavigationCoarseNode> Nodes;
		for (int32 Y = Rect.Min.Y; Y < Rect.Max.Y; ++Y)
		{
			for (int32 X = Rect.Min.X; X < Rect.Max.X; ++X)
			{
				Nodes.Add(FIntPoint(X, Y), {FVector3d(X * 640.0, Y * 640.0, 0.0), true});
			}
		}
		return Nodes;
	}
};

bool FVoxelLandNavigationCoarseRouteTest::RunTest(const FString& Parameters)
{
	using EStatus = EVoxelLandNavigationRouteStatus;
	FVoxelLandNavigationRouteRequest Request;
	Request.Window = FIntRect(0, 0, 4, 3);
	Request.FiniteDomain = Request.Window;
	Request.Start = FIntPoint(0, 0);
	Request.Goal = FIntPoint(3, 0);
	TMap<FIntPoint, FVoxelLandNavigationCoarseNode> Nodes = FVoxelLandCoarseRouteFixture::BuildNodes(Request.Window);

	const FVoxelLandNavigationRoute Flat = FVoxelLandNavigationCoarseRouter::Route(Request, Nodes);
	TestTrue(TEXT("Flat route reaches goal"),
		Flat.Status == EStatus::Complete && Flat.Cells.Num() == 4 && Flat.Cells.Last() == Request.Goal);
	Request.CostRevision = 2;
	const FVoxelLandNavigationRoute Road =
		FVoxelLandNavigationCoarseRouter::Route(Request, Nodes, FVoxelLandCoarseRouteFixture::RoadCost);
	TestTrue(TEXT("Road costs prefer the longer route"), Road.Status == EStatus::Complete && Road.Cells.Num() == 6
															 && Road.Cells.Contains(FIntPoint(1, 1))
															 && Road.CostRevision == 2);
	const FVoxelLandNavigationRoute Invalid =
		FVoxelLandNavigationCoarseRouter::Route(Request, Nodes, FVoxelLandCoarseRouteFixture::InvalidCost);
	TestTrue(TEXT("Negative host edge cost is invalid"), Invalid.Status == EStatus::Invalid);

	Request.MaxExpansions = 1;
	const FVoxelLandNavigationRoute Limited = FVoxelLandNavigationCoarseRouter::Route(Request, Nodes);
	TestTrue(TEXT("Node budget returns a verified prefix"),
		Limited.Status == EStatus::SearchLimit && Limited.Expansions == 1 && Limited.Cells.Num() == 1);

	Request.MaxExpansions = 24;
	Request.MaxPendingTiles = 2;
	for (int32 Row = 0; Row < 3; ++Row)
	{
		Nodes.Remove(FIntPoint(2, Row));
	}
	const FVoxelLandNavigationRoute Pending = FVoxelLandNavigationCoarseRouter::Route(Request, Nodes);
	TestTrue(TEXT("Missing terrain returns bounded tile demand"),
		Pending.Status == EStatus::PendingTiles && Pending.PendingTiles.Num() == 2 && Pending.Cells.Num() == 2
			&& Pending.Cells.Last().X == 1);
	const FVoxelLandNavigationCoarseNode OriginalGoal = Nodes.FindChecked(Request.Goal);
	Nodes.Add(Request.Goal, {});
	const FVoxelLandNavigationRoute EmptyGoal = FVoxelLandNavigationCoarseRouter::Route(Request, Nodes);
	TestTrue(TEXT("Known empty goal requires no lookahead"),
		EmptyGoal.Status == EStatus::Unreachable && EmptyGoal.Expansions == 0 && EmptyGoal.PendingTiles.IsEmpty());
	Nodes.Add(Request.Goal, OriginalGoal);
	for (int32 Row = 0; Row < 3; ++Row)
	{
		Nodes.Add(FIntPoint(2, Row), {});
	}
	const FVoxelLandNavigationRoute Blocked = FVoxelLandNavigationCoarseRouter::Route(Request, Nodes);
	TestTrue(TEXT("Known blocked cells are unreachable"),
		Blocked.Status == EStatus::Unreachable && Blocked.PendingTiles.IsEmpty());

	Request.FiniteDomain.Reset();
	Request.Goal = FIntPoint(7, 0);
	for (int32 WindowStart = 0; WindowStart <= 4; WindowStart += 2)
	{
		Request.Window = FIntRect(WindowStart, 0, WindowStart + 4, 3);
		Nodes = FVoxelLandCoarseRouteFixture::BuildNodes(Request.Window);
		const FVoxelLandNavigationRoute Segment = FVoxelLandNavigationCoarseRouter::Route(Request, Nodes);
		TestTrue(TEXT("An infinite route advances through a bounded window"),
			!Segment.Cells.IsEmpty() && Segment.Cells.Last().X > Request.Start.X
				&& Segment.Expansions <= Request.MaxExpansions);
		if (Segment.Cells.IsEmpty())
		{
			return false;
		}
		TestTrue(TEXT("Window limit is distinct from destination arrival"),
			Segment.Status == (WindowStart == 4 ? EStatus::Complete : EStatus::WindowLimit));
		Request.Start = Segment.Cells.Last();
	}
	return true;
}

#endif
