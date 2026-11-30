#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Assets/Graphs/VoxelLandTerrainGraph.h"
#include "Data/Graph/Schema/VoxelLandBuiltinNode.h"
#include "Data/Graph/Sources/VoxelLandGraphOutputs.h"
#include "Data/Navigation/VoxelLandNavigationCoarseNode.h"
#include "Data/Navigation/VoxelLandNavigationDemandStats.h"
#include "Data/Navigation/VoxelLandNavigationRoute.h"
#include "Data/Navigation/VoxelLandNavigationRouteRequest.h"
#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Data/Navigation/VoxelLandNavigationTileResult.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Data/World/Streaming/VoxelLandFieldStreamingStats.h"
#include "Data/World/Streaming/VoxelLandTestBarrier.h"
#include "Generation/Navigation/VoxelLandNavigationCoarseRouter.h"
#include "VoxelLandRecastProfile.h"
#include "VoxelLandRecastSurface.h"
#include "VoxelLandRecastTileProduct.h"
#include "World/VoxelLandWorld.h"
#include "Async/Async.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UObject/StrongObjectPtr.h"

struct FVoxelLandRecastFixtureBatch
{
	TArray<FVoxelLandRecastTileProduct> Tiles;
	bool bIsReady = false;
};

class FVoxelLandRecastFixtureBuild final
{
public:
	using FTilePtr = TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe>;
	TArray<FTilePtr> Geometry;
	TArray<FVoxelLandRecastProfile> Profiles;

	FVoxelLandRecastFixtureBatch operator()() const
	{
		FVoxelLandRecastFixtureBatch Result;
		Result.Tiles.Reserve(Geometry.Num() * Profiles.Num());
		for (const FVoxelLandRecastProfile& Profile : Profiles)
		{
			for (const FTilePtr& Tile : Geometry)
			{
				if (!FVoxelLandRecastSurface::BuildTile(*Tile, Profile, Result.Tiles.AddDefaulted_GetRef()))
				{
					return {};
				}
			}
		}
		Result.bIsReady = true;
		return Result;
	}
};

class FVoxelLandRecastGeneratedTilesCommand final : public IAutomationLatentCommand
{
public:
	static constexpr double SurfaceCm = 50.0;
	static constexpr int32 NumTiles = 2;
	static constexpr int32 NumProfiles = 2;
	static constexpr uint8 LastLOD = 1;
	static constexpr int32 FirstRouteTile = 3;
	static constexpr int32 LastWindow = 5;
	static constexpr double TileWidthCm = 3200.0;

	FVoxelLandRecastGeneratedTilesCommand(FAutomationTestBase& InTest, UWorld& InWorld, AVoxelLandWorld& InTerrain,
		UVoxelLandWorldConfig& InConfig, bool bInInfinite, bool bInStreamed)
		: Test(InTest)
		, World(InWorld)
		, Terrain(InTerrain)
		, Config(&InConfig)
		, WindowStart(bInStreamed ? FirstRouteTile : 0)
		, SampleLOD(bInStreamed ? LastLOD : 0)
		, bIsInfinite(bInInfinite)
		, bIsStreamed(bInStreamed)
	{
		Profiles.AddDefaulted();
		FVoxelLandRecastProfile& Large = Profiles.AddDefaulted_GetRef();
		Large.RadiusCm = 90.0;
		Large.HeightCm = 250.0;
	}

	bool Update() override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_NavigationReferenceFixture);
		Terrain.Tick(0.016f);
		if (FPlatformTime::Seconds() > Deadline)
		{
			Test.AddError(TEXT("Timed out waiting for generated navigation/Recast tiles."));
			return Finish();
		}
		if (Terrain.bInitializing)
		{
			return false;
		}
		if (!bIsRequested)
		{
			return RequestTiles();
		}
		if (!PendingBuild.IsValid())
		{
			return StartRecastBuildWhenReady();
		}
		if (!PendingBuild.IsReady())
		{
			return false;
		}

		const FVoxelLandRecastFixtureBatch Batch = PendingBuild.Get();
		PendingBuild = {};
		if (!Test.TestTrue(TEXT("Recast generated all profile tiles"), Batch.bIsReady))
		{
			return Finish();
		}
		VerifyPaths(Batch);
		if (bIsStreamed)
		{
			if (WindowStart == LastWindow)
			{
				Test.TestTrue(TEXT("Host consumed a ready path while lookahead was pending"), bHasAdvancedWhilePending);
				Test.TestTrue(TEXT("Host waited at the last verified point and then resumed"),
					bHasWaitedAtLimit && CurrentAnchor.X > LastWindow * TileWidthCm);
				return Finish();
			}
			RetainedTile = Geometry.Last();
			RetiredKey = Keys[0];
			++WindowStart;
		}
		else
		{
			if (SampleLOD == LastLOD)
			{
				return Finish();
			}
			++SampleLOD;
		}
		Geometry.Reset();
		bIsRequested = false;
		return false;
	}

	static void Configure(UVoxelLandWorldConfig& WorldConfig, bool bInfinite)
	{
		WorldConfig.TerrainSource = EVoxelLandTerrainSource::HeightTerrain;
		WorldConfig.WorldExtent = bInfinite ? EVoxelLandWorldExtent::Infinite : EVoxelLandWorldExtent::Finite;
		WorldConfig.bGlobalErosion = false;
		WorldConfig.BaseElevationCm = SurfaceCm;
		WorldConfig.HorizontalRadius = 1;
		WorldConfig.VerticalRadius = 1;
		WorldConfig.OriginXCm = -25600;
		WorldConfig.OriginYCm = -25600;
		WorldConfig.CellsX = 16;
		WorldConfig.CellsY = 16;
		WorldConfig.GridSpacingCm = 3200;
		UVoxelLandTerrainGraph* Graph = NewObject<UVoxelLandTerrainGraph>(&WorldConfig);
		Graph->Nodes.SetNum(2);
		FVoxelLandGraphNodeRecord& Constant = Graph->Nodes[0];
		Constant.Id = FGuid(1, 0, 0, 1);
		Constant.OperatorId = VoxelLandBuiltinNodeId(EVoxelLandBuiltinNode::FloatConstant);
		Constant.Pins.SetNum(2);
		Constant.Pins[0].Id = FGuid(2, 0, 1, 1);
		Constant.Pins[1].Id = FGuid(2, 0, 1, 2);
		Constant.Pins[1].bOutput = true;

		FVoxelLandGraphNodeRecord& Output = Graph->Nodes[1];
		Output.Id = FGuid(1, 0, 0, 2);
		Output.OperatorId = VoxelLandBuiltinNodeId(EVoxelLandBuiltinNode::FloatOutput);
		Output.Pins.SetNum(1);
		Output.Pins[0].Id = FGuid(2, 0, 2, 1);
		FVoxelLandGraphOutputs::SetName(Output, TEXT("Navigation Plane"));
		FVoxelLandGraphLinkRecord& Wire = Graph->Links.AddDefaulted_GetRef();
		Wire.SourceNode = Constant.Id;
		Wire.SourcePin = Constant.Pins[1].Id;
		Wire.TargetNode = Output.Id;
		Wire.TargetPin = Output.Pins[0].Id;
		WorldConfig.Graph = Graph;
		WorldConfig.TerrainOutputId = Output.Id;
	}

private:
	bool RequestTiles()
	{
		FVoxelLandNavigationTileRequest Requests[NumTiles];
		for (int32 Index = 0; Index < NumTiles; ++Index)
		{
			Requests[Index].Tile.X = WindowStart + Index;
			Requests[Index].MinZ = -8;
			Requests[Index].MaxZ = 8;
			Requests[Index].SampleLOD = SampleLOD;
			if (!bIsInfinite)
			{
				const int64 East = bIsStreamed ? int64(LastWindow + NumTiles) * 32 : 64;
				Requests[Index].Domain =
					FVoxelLandNavigationLatticeBounds{FInt64Vector(-64, -64, -32), FInt64Vector(East, 64, 32)};
			}
		}
		if (bIsStreamed && WindowStart == FirstRouteTile + 1)
		{
			Barrier = MakeShared<FVoxelLandTestBarrier, ESPMode::ThreadSafe>();
			Terrain.SetNextTestBarrier(Barrier);
		}
		const FVoxelLandNavigationTileResult Result = Terrain.UpdateNavigationDemand(Consumer, Requests, Keys);
		if ((Result.Status != EVoxelLandNavigationTileStatus::Pending
				&& Result.Status != EVoxelLandNavigationTileStatus::Ready)
			|| Keys.Num() != NumTiles)
		{
			Test.AddError(TEXT("Could not request two generated navigation tiles. ") + Result.Error + TEXT(" ")
						  + Terrain.LastInitializationError);
			return Finish();
		}
		if (RetainedTile)
		{
			FVoxelLandRecastFixtureBuild::FTilePtr Obsolete;
			Test.TestTrue(TEXT("Handoff releases the old tail"),
				Terrain.GetNavigationTile(RetiredKey, Obsolete).Status == EVoxelLandNavigationTileStatus::Stale);
		}
		bIsRequested = true;
		return false;
	}

	bool HoldLookaheadDuringGeneration()
	{
		if (!Barrier->Reached->Wait(0))
		{
			return false;
		}
		FVoxelLandRecastFixtureBuild::FTilePtr Ahead;
		Test.TestTrue(TEXT("Held source chunk keeps the next tile pending"),
			Terrain.GetNavigationTile(Keys.Last(), Ahead).Status == EVoxelLandNavigationTileStatus::Pending);
		if (HoldSteps == 0)
		{
			const FVector3d Before = CurrentAnchor;
			CurrentAnchor = VerifiedEnd;
			bHasAdvancedWhilePending = CurrentAnchor.X > Before.X;
			++HoldSteps;
			return false;
		}
		bHasWaitedAtLimit = CurrentAnchor == VerifiedEnd;
		Barrier->Release->Trigger();
		Barrier.Reset();
		return false;
	}

	bool StartRecastBuildWhenReady()
	{
		if (Barrier)
		{
			return HoldLookaheadDuringGeneration();
		}
		TArray<FVoxelLandRecastFixtureBuild::FTilePtr> Ready;
		for (const uint64 Key : Keys)
		{
			FVoxelLandRecastFixtureBuild::FTilePtr Tile;
			const FVoxelLandNavigationTileResult Result = Terrain.GetNavigationTile(Key, Tile);
			if (Result.Status == EVoxelLandNavigationTileStatus::Pending)
			{
				return false;
			}
			if (Result.Status != EVoxelLandNavigationTileStatus::Ready || !Tile)
			{
				Test.AddError(TEXT("Generated navigation export failed. ") + Result.Error);
				return Finish();
			}
			Ready.Add(MoveTemp(Tile));
		}
		if (RetainedTile)
		{
			Test.TestTrue(TEXT("Overlapping corridor keeps the same publication"), Ready[0] == RetainedTile);
		}
		Geometry = Ready;
		PendingBuild = Async(EAsyncExecution::ThreadPool, FVoxelLandRecastFixtureBuild{MoveTemp(Ready), Profiles});
		return false;
	}

	void VerifyCoarseWindow()
	{
		TMap<FIntPoint, FVoxelLandNavigationCoarseNode> Nodes;
		for (const FVoxelLandRecastFixtureBuild::FTilePtr& Tile : Geometry)
		{
			Nodes.Add(Tile->Layout.Request.Tile, FVoxelLandNavigationCoarseRouter::SampleTile(*Tile));
		}
		FVoxelLandNavigationRouteRequest Request;
		Request.Start = FIntPoint(WindowStart, 0);
		Request.Goal = FIntPoint(LastWindow + 1, 0);
		Request.Window = FIntRect(WindowStart, 0, WindowStart + NumTiles, 1);
		Request.MaxExpansions = NumTiles;
		if (!bIsInfinite)
		{
			Request.FiniteDomain = FIntRect(FirstRouteTile, 0, LastWindow + NumTiles, 1);
		}
		const FVoxelLandNavigationRoute Route = FVoxelLandNavigationCoarseRouter::Route(Request, Nodes);
		const EVoxelLandNavigationRouteStatus Expected = WindowStart == LastWindow
														   ? EVoxelLandNavigationRouteStatus::Complete
														   : EVoxelLandNavigationRouteStatus::WindowLimit;
		Test.TestTrue(TEXT("Generated coarse window provides a bounded route prefix"),
			Route.Status == Expected && Route.Cells.Num() == NumTiles && Route.Expansions <= NumTiles);
	}

	void VerifyPaths(const FVoxelLandRecastFixtureBatch& Batch)
	{
		if (bIsStreamed)
		{
			VerifyCoarseWindow();
		}
		int64 BackendBytes = 0;
		const double OffsetX = WindowStart * TileWidthCm;
		const FVector3d Start = RetainedTile ? CurrentAnchor : FVector3d(OffsetX + 800.0, 1600.0, SurfaceCm);
		const FVector3d Goal(OffsetX + 5600.0, 1600.0, SurfaceCm);
		const FVector3d Projection(100.0, 100.0, 100.0);
		for (int32 ProfileIndex = 0; ProfileIndex < NumProfiles; ++ProfileIndex)
		{
			FVoxelLandRecastSurface Surface;
			if (!Test.TestTrue(TEXT("Create tiled navigation for profile"),
					Surface.Initialize(Profiles[ProfileIndex], Geometry[0]->Layout, NumTiles)))
			{
				continue;
			}
			const int32 First = ProfileIndex * NumTiles;
			Test.TestTrue(TEXT("Install first tile"), Surface.InstallTile(Batch.Tiles[First]));
			Test.TestTrue(TEXT("Install second tile"), Surface.InstallTile(Batch.Tiles[First + 1]));
			TArray<FVector3d> Path;
			const bool bFound = Surface.FindPath(Start, Goal, Projection, Path);
			Test.TestTrue(TEXT("Route crosses generated tile boundary"), bFound);
			if (bIsStreamed && ProfileIndex == 0 && bFound)
			{
				VerifiedEnd = Path.Last();
				CurrentAnchor = FMath::Lerp(Start, VerifiedEnd, 0.75);
			}
			Test.TestFalse(TEXT("Route cannot cross outside the loaded tiles"),
				Surface.FindPath(Start, FVector3d(OffsetX + 6600.0, 1600.0, SurfaceCm), Projection, Path));
			BackendBytes += Surface.GetResidentTileBytes();
			Surface.RemoveTile(FIntPoint(WindowStart + 1, 0));
			Test.TestFalse(TEXT("Route waits for released tile"), Surface.FindPath(Start, Goal, Projection, Path));
		}
		const FVoxelLandNavigationDemandStats Stats = Terrain.GetNavigationStats();
		FVoxelLandFieldStreamingStats FieldStats;
		if (Terrain.GetFieldStreamingStats(FieldStats))
		{
			Test.AddInfo(
				FString::Printf(TEXT("NavigationFixture lod=%u infinite=%d window=%d triangles=%d geometryBytes=%lld ")
									TEXT("backendBytes=%lld densityBytes=%lld requested=%d"),
					uint32(SampleLOD), int32(bIsInfinite), WindowStart,
					(Geometry[0]->Indices.Num() + Geometry[1]->Indices.Num()) / 3, Stats.RetainedGeometryBytes,
					BackendBytes, FieldStats.ResidentDensityBytes, Stats.RequestedTiles));
		}
	}

	bool Finish()
	{
		if (Barrier)
		{
			Barrier->Release->Trigger();
		}
		Terrain.ReleaseNavigationDemand(Consumer);
		Terrain.Shutdown();
		World.DestroyWorld(false);
		GEngine->DestroyWorldContext(&World);
		World.RemoveFromRoot();
		return true;
	}

	FAutomationTestBase& Test;
	UWorld& World;
	AVoxelLandWorld& Terrain;
	TStrongObjectPtr<UVoxelLandWorldConfig> Config;
	FGuid Consumer = FGuid::NewGuid();
	TArray<uint64> Keys;
	TArray<FVoxelLandRecastFixtureBuild::FTilePtr> Geometry;
	TArray<FVoxelLandRecastProfile> Profiles;
	TFuture<FVoxelLandRecastFixtureBatch> PendingBuild;
	double Deadline = FPlatformTime::Seconds() + 25.0;
	FVoxelLandRecastFixtureBuild::FTilePtr RetainedTile;
	TSharedPtr<FVoxelLandTestBarrier, ESPMode::ThreadSafe> Barrier;
	FVector3d CurrentAnchor = FVector3d::ZeroVector;
	FVector3d VerifiedEnd = FVector3d::ZeroVector;
	uint64 RetiredKey = 0;
	int32 WindowStart = 0;
	int32 HoldSteps = 0;
	uint8 SampleLOD = 0;
	bool bIsInfinite = false;
	bool bIsStreamed = false;
	bool bIsRequested = false;
	bool bHasAdvancedWhilePending = false;
	bool bHasWaitedAtLimit = false;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandRecastGeneratedTilesTest, "VoxelLand.Navigation.Recast.GeneratedTiles",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandRecastLookaheadTest, "VoxelLand.Navigation.Recast.Lookahead",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandRecastFiniteRouteTest, "VoxelLand.Navigation.Recast.FiniteRoute",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

static bool QueueVoxelLandRecastWorldTest(FAutomationTestBase& Test, bool bInfinite, bool bStreamed)
{
	if (!Test.TestNotNull(TEXT("Engine available"), GEngine))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!Test.TestNotNull(TEXT("Game world"), World))
	{
		return false;
	}
	World->AddToRoot();
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	AVoxelLandWorld* Terrain = World->SpawnActor<AVoxelLandWorld>();
	UVoxelLandWorldConfig* Config = NewObject<UVoxelLandWorldConfig>();
	if (Test.TestNotNull(TEXT("Terrain actor"), Terrain))
	{
		FVoxelLandRecastGeneratedTilesCommand::Configure(*Config, bInfinite);
		Terrain->bDataOnly = true;
		Terrain->DispatchBeginPlay();
		if (Test.TestTrue(
				TEXT("Start reference terrain"), Terrain->InitializeFromConfig(Config, FIntVector::ZeroValue)))
		{
			ADD_LATENT_AUTOMATION_COMMAND(
				FVoxelLandRecastGeneratedTilesCommand(Test, *World, *Terrain, *Config, bInfinite, bStreamed));
			return true;
		}
		Test.AddError(Terrain->LastInitializationError);
		Terrain->Shutdown();
	}
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	World->RemoveFromRoot();
	return false;
}

bool FVoxelLandRecastGeneratedTilesTest::RunTest(const FString& Parameters)
{
	return QueueVoxelLandRecastWorldTest(*this, false, false);
}

bool FVoxelLandRecastLookaheadTest::RunTest(const FString& Parameters)
{
	return QueueVoxelLandRecastWorldTest(*this, true, true);
}

bool FVoxelLandRecastFiniteRouteTest::RunTest(const FString& Parameters)
{
	return QueueVoxelLandRecastWorldTest(*this, false, true);
}

#endif
