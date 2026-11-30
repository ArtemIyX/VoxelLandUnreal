#include "Generation/Navigation/VoxelLandNavigationCoarseRouter.h"

#include "Data/Navigation/VoxelLandNavigationCoarseEdge.h"
#include "Data/Navigation/VoxelLandNavigationCoarseNode.h"
#include "Data/Navigation/VoxelLandNavigationRoute.h"
#include "Data/Navigation/VoxelLandNavigationRouteRequest.h"
#include "Algo/Reverse.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

struct FVoxelLandCoarseOpenNode
{
	FIntPoint Cell;
	double Cost;
	int64 GoalDistance = 0;

	bool operator<(const FVoxelLandCoarseOpenNode& Other) const
	{
		if (Cost != Other.Cost)
		{
			return Cost < Other.Cost;
		}
		if (GoalDistance != Other.GoalDistance)
		{
			return GoalDistance < Other.GoalDistance;
		}
		return Cell.X == Other.Cell.X ? Cell.Y < Other.Cell.Y : Cell.X < Other.Cell.X;
	}
};

class FVoxelLandCoarseRouteSearch final
{
public:
	static constexpr int32 MaxWindowExtent = 128;
	static constexpr int32 MaxSearchNodes = 4096;
	static constexpr int32 MaxPending = 128;
	static inline const FIntPoint Directions[] = {{-1, 0}, {0, -1}, {0, 1}, {1, 0}};

	const FVoxelLandNavigationRouteRequest& Request;
	const TMap<FIntPoint, FVoxelLandNavigationCoarseNode>& Nodes;
	FVoxelLandNavigationRoute Result;
	TArray<FVoxelLandCoarseOpenNode> Open;
	TMap<FIntPoint, double> BestCosts;
	TMap<FIntPoint, FIntPoint> Predecessors;
	TSet<FIntPoint> Pending;
	FVoxelLandCoarseOpenNode Best;
	double MaxGrade = 0.0;
	bool bHasWindowFrontier = false;

	[[nodiscard]] bool IsValid() const;
	[[nodiscard]] int64 GoalDistance(FIntPoint Cell) const;
	[[nodiscard]] bool VisitNeighbor(const FVoxelLandCoarseOpenNode& Current, FIntPoint Next,
		TFunctionRef<TOptional<double>(const FVoxelLandNavigationCoarseEdge&)> GetCost);
	void BuildResult(FIntPoint Last, EVoxelLandNavigationRouteStatus Status);
};

bool FVoxelLandCoarseRouteSearch::IsValid() const
{
	const int64 Width = int64(Request.Window.Max.X) - Request.Window.Min.X;
	const int64 Height = int64(Request.Window.Max.Y) - Request.Window.Min.Y;
	const bool bInsideDomain =
		!Request.FiniteDomain
		|| (Request.FiniteDomain->Contains(Request.Start) && Request.FiniteDomain->Contains(Request.Goal));
	return Width > 0 && Width <= MaxWindowExtent && Height > 0 && Height <= MaxWindowExtent
		&& Request.Window.Min.X > MIN_int32 && Request.Window.Min.Y > MIN_int32 && Request.Window.Max.X < MAX_int32
		&& Request.Window.Max.Y < MAX_int32 && Request.Window.Contains(Request.Start) && bInsideDomain
		&& Request.MaxExpansions > 0 && Request.MaxExpansions <= MaxSearchNodes && Request.MaxPendingTiles > 0
		&& Request.MaxPendingTiles <= MaxPending && FMath::IsFinite(Request.MaxSlopeDegrees)
		&& Request.MaxSlopeDegrees >= 0 && Request.MaxSlopeDegrees < 90
		&& Nodes.Num() <= MaxWindowExtent * MaxWindowExtent;
}

int64 FVoxelLandCoarseRouteSearch::GoalDistance(FIntPoint Cell) const
{
	return FMath::Abs(int64(Cell.X) - Request.Goal.X) + FMath::Abs(int64(Cell.Y) - Request.Goal.Y);
}

bool FVoxelLandCoarseRouteSearch::VisitNeighbor(const FVoxelLandCoarseOpenNode& Current, FIntPoint Next,
	TFunctionRef<TOptional<double>(const FVoxelLandNavigationCoarseEdge&)> GetCost)
{
	if (Request.FiniteDomain && !Request.FiniteDomain->Contains(Next))
	{
		return true;
	}
	if (!Request.Window.Contains(Next))
	{
		bHasWindowFrontier = true;
		return true;
	}
	const FVoxelLandNavigationCoarseNode* Node = Nodes.Find(Next);
	if (!Node)
	{
		Pending.Add(Next);
		return true;
	}
	if (!Node->bHasSurface)
	{
		return true;
	}

	const FVector3d& From = Nodes.FindChecked(Current.Cell).AnchorCm;
	const FVector3d& To = Node->AnchorCm;
	const FVector3d Difference = To - From;
	const double XYDistance = Difference.Size2D();
	if (From.ContainsNaN() || To.ContainsNaN() || !FMath::IsFinite(XYDistance) || XYDistance <= 0)
	{
		return false;
	}
	if (FMath::Abs(Difference.Z) > MaxGrade * XYDistance)
	{
		return true;
	}
	const TOptional<double> EdgeCost = GetCost({Current.Cell, Next, From, To, Difference.Size()});
	if (!EdgeCost)
	{
		return true;
	}
	const double Cost = Current.Cost + EdgeCost.GetValue();
	if (!FMath::IsFinite(Cost) || EdgeCost.GetValue() < 0.0)
	{
		return false;
	}
	const double* Previous = BestCosts.Find(Next);
	if (!Previous || Cost < *Previous)
	{
		BestCosts.Add(Next, Cost);
		Predecessors.Add(Next, Current.Cell);
		Open.HeapPush({Next, Cost, GoalDistance(Next)});
	}
	return true;
}

void FVoxelLandCoarseRouteSearch::BuildResult(FIntPoint Last, EVoxelLandNavigationRouteStatus Status)
{
	Result.Status = Status;
	for (FIntPoint Cell = Last;; Cell = Predecessors.FindChecked(Cell))
	{
		Result.Cells.Add(Cell);
		if (Cell == Request.Start)
		{
			break;
		}
	}
	Algo::Reverse(Result.Cells);
	if (Status == EVoxelLandNavigationRouteStatus::Complete)
	{
		return;
	}
	Result.PendingTiles.Reserve(Pending.Num());
	for (const FIntPoint Cell : Pending)
	{
		Result.PendingTiles.Add(Cell);
	}
	Result.PendingTiles.Sort([this](FIntPoint A, FIntPoint B) {
		const int64 DistanceA = GoalDistance(A);
		const int64 DistanceB = GoalDistance(B);
		return DistanceA == DistanceB ? (A.X == B.X ? A.Y < B.Y : A.X < B.X) : DistanceA < DistanceB;
	});
	Result.PendingTiles.SetNum(FMath::Min(Result.PendingTiles.Num(), Request.MaxPendingTiles), EAllowShrinking::No);
}

TOptional<double> FVoxelLandNavigationCoarseRouter::GetBaseCost(const FVoxelLandNavigationCoarseEdge& Edge)
{
	return Edge.BaseCost;
}

FVoxelLandNavigationRoute FVoxelLandNavigationCoarseRouter::Route(
	const FVoxelLandNavigationRouteRequest& Request, const TMap<FIntPoint, FVoxelLandNavigationCoarseNode>& Nodes)
{
	return Route(Request, Nodes, GetBaseCost);
}

FVoxelLandNavigationRoute FVoxelLandNavigationCoarseRouter::Route(const FVoxelLandNavigationRouteRequest& Request,
	const TMap<FIntPoint, FVoxelLandNavigationCoarseNode>& Nodes,
	TFunctionRef<TOptional<double>(const FVoxelLandNavigationCoarseEdge&)> GetCost)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_NavigationCoarseRoute);
	using EStatus = EVoxelLandNavigationRouteStatus;
	FVoxelLandCoarseRouteSearch Search{Request, Nodes};
	Search.Result.CostRevision = Request.CostRevision;
	if (!Search.IsValid())
	{
		return MoveTemp(Search.Result);
	}
	const FVoxelLandNavigationCoarseNode* Start = Nodes.Find(Request.Start);
	if (!Start)
	{
		Search.Result.Status = EStatus::PendingTiles;
		Search.Result.PendingTiles.Add(Request.Start);
		return MoveTemp(Search.Result);
	}
	if (!Start->bHasSurface || Start->AnchorCm.ContainsNaN())
	{
		Search.Result.Status = Start->bHasSurface ? EStatus::Invalid : EStatus::Unreachable;
		return MoveTemp(Search.Result);
	}
	const FVoxelLandNavigationCoarseNode* Goal = Nodes.Find(Request.Goal);
	if (Request.Window.Contains(Request.Goal) && Goal && (!Goal->bHasSurface || Goal->AnchorCm.ContainsNaN()))
	{
		Search.Result.Status = Goal->bHasSurface ? EStatus::Invalid : EStatus::Unreachable;
		return MoveTemp(Search.Result);
	}
	Search.MaxGrade = FMath::Tan(FMath::DegreesToRadians(Request.MaxSlopeDegrees));
	Search.Best = {Request.Start, 0.0, Search.GoalDistance(Request.Start)};
	Search.BestCosts.Add(Request.Start, 0.0);
	Search.Open.HeapPush(Search.Best);
	while (!Search.Open.IsEmpty() && Search.Result.Expansions < Request.MaxExpansions)
	{
		FVoxelLandCoarseOpenNode Current;
		Search.Open.HeapPop(Current, EAllowShrinking::No);
		if (Current.Cost != Search.BestCosts.FindChecked(Current.Cell))
		{
			continue;
		}
		++Search.Result.Expansions;
		if (Current.Cell == Request.Goal)
		{
			Search.BuildResult(Current.Cell, EStatus::Complete);
			return MoveTemp(Search.Result);
		}
		if (Current.GoalDistance < Search.Best.GoalDistance)
		{
			Search.Best = Current;
		}
		for (const FIntPoint Step : FVoxelLandCoarseRouteSearch::Directions)
		{
			if (!Search.VisitNeighbor(Current, Current.Cell + Step, GetCost))
			{
				Search.Result.Status = EStatus::Invalid;
				return MoveTemp(Search.Result);
			}
		}
	}

	EStatus Status = EStatus::Unreachable;
	if (!Search.Open.IsEmpty())
	{
		Status = EStatus::SearchLimit;
	}
	else if (!Search.Pending.IsEmpty())
	{
		Status = EStatus::PendingTiles;
	}
	else if (Search.bHasWindowFrontier)
	{
		Status = EStatus::WindowLimit;
	}
	if (Status == EStatus::Unreachable)
	{
		Search.Result.Status = Status;
	}
	else
	{
		Search.BuildResult(Search.Best.Cell, Status);
	}
	return MoveTemp(Search.Result);
}
