#if WITH_DEV_AUTOMATION_TESTS

#include "Data/Assets/Graphs/VoxelLandTerrainGraph.h"
#include "Data/Graph/Schema/VoxelLandBuiltinNode.h"
#include "Data/Graph/Sources/VoxelLandGraphOutputs.h"
#include "Data/Navigation/VoxelLandNavigationDemandStats.h"
#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Data/Navigation/VoxelLandNavigationTileResult.h"
#include "Data/Terrain/Worlds/VoxelLandWorldConfig.h"
#include "Data/World/Streaming/VoxelLandFieldStreamingStats.h"
#include "World/Collision/VoxelLandCollisionWorldView.h"
#include "World/VoxelLandWorld.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StrongObjectPtr.h"

class FVoxelLandNavigationDemandCommand final : public IAutomationLatentCommand
{
public:
	explicit FVoxelLandNavigationDemandCommand(FAutomationTestBase& InTest)
		: Test(InTest)
		, FirstConfig(MakeConfig(25))
		, NextConfig(MakeConfig(75))
	{
	}

	bool Begin()
	{
		World = UWorld::CreateWorld(EWorldType::Game, false);
		if (!Test.TestNotNull(TEXT("Create data-only navigation test world"), World))
		{
			return false;
		}
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		Terrain = World->SpawnActor<AVoxelLandWorld>();
		if (!Test.TestNotNull(TEXT("Spawn real terrain actor"), Terrain))
		{
			Finish();
			return false;
		}
		Terrain->bDataOnly = true;
		Terrain->WorkerCount = 1;
		Terrain->MaxResidentChunks = 128;
		Terrain->DispatchBeginPlay();
		if (!Test.TestTrue(TEXT("Begin first canonical terrain generation"),
				Terrain->InitializeFromConfig(FirstConfig.Get(), FIntVector::ZeroValue)))
		{
			Finish();
			return false;
		}
		return true;
	}

	bool Update() override
	{
		Terrain->Tick(1.0f / 60.0f);
		if (FPlatformTime::Seconds() >= Deadline)
		{
			Test.AddError(FString::Printf(TEXT("Navigation demand timed out in stage %d: %s"),
				static_cast<int32>(Stage), *Terrain->LastInitializationError));
			return Finish();
		}
		switch (Stage)
		{
			case EStage::FirstTerrain:
				return Terrain->bInitializing ? false : StartShared();
			case EStage::SharedReady:
				return CheckShared();
			case EStage::CancelWorker:
				return CancelWorker();
			case EStage::DrainCancelled:
				return CheckCancellation();
			case EStage::ReplaceWorker:
				return ReplaceTerrain();
			case EStage::NextTerrain:
				return Terrain->bInitializing ? false : StartReplacement();
			case EStage::ReplacementReady:
				return CheckReplacement();
			case EStage::FiniteEdges:
				return CheckFiniteEdges();
		}
		return Finish();
	}

private:
	using EStatus = EVoxelLandNavigationTileStatus;
	using FTilePtr = TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe>;

	enum class EStage : uint8
	{
		FirstTerrain,
		SharedReady,
		CancelWorker,
		DrainCancelled,
		ReplaceWorker,
		NextTerrain,
		ReplacementReady,
		FiniteEdges
	};

	static UVoxelLandWorldConfig* MakeConfig(int32 ElevationCm)
	{
		UVoxelLandWorldConfig* Config = NewObject<UVoxelLandWorldConfig>();
		Config->TerrainSource = EVoxelLandTerrainSource::HeightTerrain;
		Config->WorldExtent = EVoxelLandWorldExtent::Finite;
		Config->VoxelSizeCm = 100;
		Config->BaseElevationCm = ElevationCm;
		Config->bGlobalErosion = false;
		Config->OriginXCm = -25600;
		Config->OriginYCm = -25600;
		Config->GridSpacingCm = 3200;
		Config->CellsX = 16;
		Config->CellsY = 16;
		UVoxelLandTerrainGraph* Graph = NewObject<UVoxelLandTerrainGraph>(Config);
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
		FVoxelLandGraphOutputs::SetName(Output, TEXT("Height"));
		FVoxelLandGraphLinkRecord& Link = Graph->Links.AddDefaulted_GetRef();
		Link.SourceNode = Constant.Id;
		Link.SourcePin = Constant.Pins[1].Id;
		Link.TargetNode = Output.Id;
		Link.TargetPin = Output.Pins[0].Id;
		Config->Graph = Graph;
		Config->TerrainOutputId = Output.Id;
		return Config;
	}

	bool RequireStatus(const TCHAR* Label, const FVoxelLandNavigationTileResult& Result, EStatus Expected)
	{
		if (Result.Status == Expected)
		{
			return true;
		}
		Test.AddError(FString::Printf(TEXT("%s (expected %d, got %d): %s"), Label, static_cast<int32>(Expected),
			static_cast<int32>(Result.Status), *Result.Error));
		return false;
	}

	bool Submit(const FGuid& Consumer, const FVoxelLandNavigationTileRequest& TileRequest, EStatus Expected, uint64& Key)
	{
		TArray<uint64> Keys;
		if (!RequireStatus(TEXT("Update navigation consumer"),
				Terrain->UpdateNavigationDemand(Consumer, MakeArrayView(&TileRequest, 1), Keys), Expected)
			|| !Test.TestTrue(TEXT("Single request returns one nonzero content key"), Keys.Num() == 1 && Keys[0] != 0))
		{
			return false;
		}
		Key = Keys[0];
		return true;
	}

	bool StartShared()
	{
		if (!Test.TestTrue(TEXT("Initial terrain has canonical identity"), Terrain->GetGenerationEvidence().IsSet()))
		{
			Test.AddError(Terrain->LastInitializationError);
			return Finish();
		}
		const FVoxelLandNavigationDemandStats Idle = Terrain->GetNavigationStats();
		Test.TestTrue(TEXT("Idle terrain performs no navigation work"),
			Idle.Consumers == 0 && Idle.WorkerStarts == 0 && Idle.PinnedLeases == 0);
		const FVoxelLandChunkKey CollisionKey{};
		if (!Test.TestTrue(TEXT("Acquire a separate collision consumer"),
				Terrain->UpdateCollisionDemand(CollisionConsumer, MakeArrayView(&CollisionKey, 1))))
		{
			return Finish();
		}
		Request.GridOrigin = FInt64Point(-8, -8);
		Request.Tile = FIntPoint(4, 0);
		Request.TileSizeCells = 16;
		Request.BorderCells = 2;
		Request.MinZ = -8;
		Request.MaxZ = 8;
		uint64 OtherKey = 0;
		FVoxelLandNavigationTileRequest HigherPriority = Request;
		HigherPriority.Priority = 10;
		if (!Submit(OwnerA, Request, EStatus::Pending, SharedKey)
			|| !Submit(OwnerB, HigherPriority, EStatus::Pending, OtherKey))
		{
			return Finish();
		}
		const FVoxelLandNavigationDemandStats Stats = Terrain->GetNavigationStats();
		Test.TestTrue(TEXT("Overlapping consumers share one pending extraction and one source lease"),
			SharedKey == OtherKey && Stats.Consumers == 2 && Stats.RequestedTiles == 1 && Stats.PendingTiles == 1
				&& Stats.PinnedLeases == 1 && Stats.UniqueSourceChunks > 1 && Stats.WorkerStarts == 0);
		FTilePtr Pending;
		RequireStatus(TEXT("A tile with no worker publication is pending"),
			Terrain->GetNavigationTile(SharedKey, Pending), EStatus::Pending);
		Stage = EStage::SharedReady;
		return false;
	}

	bool CheckShared()
	{
		const FVoxelLandNavigationTileResult Result = Terrain->GetNavigationTile(SharedKey, SharedGeometry);
		if (Result.Status == EStatus::Pending)
		{
			return false;
		}
		if (!RequireStatus(TEXT("Shared tile reaches Ready"), Result, EStatus::Ready)
			|| !Test.TestTrue(TEXT("Published geometry exists"), SharedGeometry.IsValid()))
		{
			return Finish();
		}
		const FVoxelLandNavigationDemandStats Ready = Terrain->GetNavigationStats();
		Test.TestTrue(TEXT("Two consumers share one immutable publication and the source pin is released"),
			Ready.Consumers == 2 && Ready.ReadyTiles == 1 && Ready.WorkerStarts == 1 && Ready.PublishedTiles == 1
				&& Ready.PinnedLeases == 0 && Ready.RetainedGeometryBytes > 0);

		uint64 DuplicateKey = 0;
		if (!Submit(OwnerA, Request, EStatus::Ready, DuplicateKey))
		{
			return Finish();
		}
		Test.TestEqual(TEXT("Identical replacement returns the existing key"), DuplicateKey, SharedKey);
		FVoxelLandNavigationTileRequest Disjoint = Request;
		Disjoint.Tile.X += 4;
		const FVoxelLandNavigationTileRequest Replacement[] = {Request, Disjoint};
		TArray<uint64> ProtectedKeys = {SharedKey};
		{
			TGuardValue<int32> Cap(Terrain->MaxResidentChunks, 1);
			RequireStatus(TEXT("A disjoint replacement refuses over-budget field demand"),
				Terrain->UpdateNavigationDemand(OwnerA, Replacement, ProtectedKeys), EStatus::BudgetRefused);
		}
		FTilePtr AfterRefusal;
		const FVoxelLandNavigationDemandStats Refusal = Terrain->GetNavigationStats();
		Test.TestTrue(TEXT("Transactional refusal preserves output, both owners, and original publication"),
			ProtectedKeys.Num() == 1 && ProtectedKeys[0] == SharedKey && Refusal.Consumers == 2
				&& Refusal.RequestedTiles == 1 && Refusal.BudgetRefusals == Ready.BudgetRefusals + 1
				&& Refusal.PinnedLeases == 0
				&& Terrain->GetNavigationTile(SharedKey, AfterRefusal).Status == EStatus::Ready
				&& AfterRefusal == SharedGeometry);

		const FVector3d LogicalOrigin = SharedGeometry->Layout.GetLogicalOriginCm();
		const FIntVector PreviousOrigin = World->OriginLocation;
		const FIntVector Delta(137, -291, 512);
		if (!Test.TestTrue(
				TEXT("Perform a real world origin rebase"), World->SetNewWorldOrigin(PreviousOrigin + Delta)))
		{
			return Finish();
		}
		Terrain->Tick(1.0f / 60.0f);
		FTilePtr AfterRebase;
		const FVoxelLandNavigationDemandStats Rebased = Terrain->GetNavigationStats();
		Test.TestTrue(TEXT("Rebase retains geometry and changes only the consumer's local placement"),
			Terrain->GetNavigationTile(SharedKey, AfterRebase).Status == EStatus::Ready && AfterRebase == SharedGeometry
				&& Rebased.WorkerStarts == Ready.WorkerStarts && Rebased.PublishedTiles == Ready.PublishedTiles
				&& LogicalOrigin - FVector3d(World->OriginLocation)
					   == LogicalOrigin - FVector3d(PreviousOrigin) - FVector3d(Delta));

		Terrain->ReleaseNavigationDemand(OwnerA);
		Test.TestTrue(TEXT("Releasing one owner preserves the other owner's tile"),
			Terrain->GetNavigationTile(SharedKey, AfterRebase).Status == EStatus::Ready
				&& Terrain->GetNavigationStats().Consumers == 1 && AfterRebase == SharedGeometry);
		FVoxelLandNavigationTileRequest Cancelled = Request;
		++Cancelled.GridRevision;
		if (!Submit(OwnerA, Cancelled, EStatus::Pending, CancelledKey))
		{
			return Finish();
		}
		Stage = EStage::CancelWorker;
		return false;
	}

	bool CancelWorker()
	{
		if (Terrain->GetNavigationStats().ActiveJobs == 0)
		{
			return false;
		}
		Terrain->ReleaseNavigationDemand(OwnerA);
		FTilePtr Query = SharedGeometry;
		Test.TestTrue(TEXT("A running tile becomes unobservable as soon as the last owner cancels"),
			Terrain->GetNavigationTile(CancelledKey, Query).Status == EStatus::Stale && Query == SharedGeometry);
		Stage = EStage::DrainCancelled;
		return false;
	}

	bool CheckCancellation()
	{
		const FVoxelLandNavigationDemandStats Stats = Terrain->GetNavigationStats();
		if (Stats.ActiveJobs > 0)
		{
			return false;
		}
		Test.TestTrue(TEXT("Cancelled work drains its pins without publishing stale geometry"),
			Stats.CancelledJobs == 1 && Stats.StaleResults == 1 && Stats.PublishedTiles == 1
				&& Stats.RequestedTiles == 1 && Stats.PinnedLeases == 0);
		TArray<uint64> Cleared = {SharedKey};
		RequireStatus(TEXT("Empty replacement clears the final shared owner"),
			Terrain->UpdateNavigationDemand(OwnerB, {}, Cleared), EStatus::Ready);
		FTilePtr Query = SharedGeometry;
		FVoxelLandCollisionWorldView Collision;
		const FVoxelLandNavigationDemandStats Empty = Terrain->GetNavigationStats();
		Test.TestTrue(TEXT("Navigation releases its cache independently of other collision consumers"),
			Cleared.IsEmpty() && Terrain->GetNavigationTile(SharedKey, Query).Status == EStatus::Stale
				&& Empty.Consumers == 0 && Empty.RetainedGeometryBytes == 0 && Empty.PinnedLeases == 0
				&& Terrain->CaptureCollisionView(CollisionConsumer, Collision));
		if (!Submit(OwnerA, Request, EStatus::Pending, ReplacementPendingKey))
		{
			return Finish();
		}
		Test.TestEqual(
			TEXT("The same request can queue again after complete release"), ReplacementPendingKey, SharedKey);
		Stage = EStage::ReplaceWorker;
		return false;
	}

	bool ReplaceTerrain()
	{
		if (Terrain->GetNavigationStats().ActiveJobs == 0)
		{
			return false;
		}
		if (!Test.TestTrue(TEXT("Start terrain replacement while navigation owns an active job"),
				Terrain->InitializeFromConfig(NextConfig.Get(), FIntVector::ZeroValue)))
		{
			return Finish();
		}
		Stage = EStage::NextTerrain;
		return false;
	}

	bool StartReplacement()
	{
		const TOptional<FVoxelLandGenerationEvidence> Evidence = Terrain->GetGenerationEvidence();
		const uint64 PriorFingerprint = SharedGeometry->Layout.Request.GenerationFingerprint;
		if (!Test.TestTrue(TEXT("Terrain replacement commits a different canonical generation"),
				Evidence.IsSet() && Evidence->GenerationFingerprint != PriorFingerprint))
		{
			Test.AddError(Terrain->LastInitializationError);
			return Finish();
		}
		FTilePtr Query;
		const FVoxelLandNavigationDemandStats Reset = Terrain->GetNavigationStats();
		Test.TestTrue(TEXT("New terrain starts without old navigation consumers, pins, or tiles"),
			Terrain->GetNavigationTile(ReplacementPendingKey, Query).Status == EStatus::Stale && !Query
				&& Reset.Consumers == 0 && Reset.ActiveJobs == 0 && Reset.PinnedLeases == 0
				&& Reset.RetainedGeometryBytes == 0);
		FVoxelLandNavigationTileRequest Old = Request;
		Old.GenerationFingerprint = PriorFingerprint;
		TArray<uint64> Protected = {SharedKey};
		RequireStatus(TEXT("Old generation demand is explicitly stale"),
			Terrain->UpdateNavigationDemand(OwnerA, MakeArrayView(&Old, 1), Protected), EStatus::Stale);
		Test.TestTrue(TEXT("Stale generation leaves output keys unchanged"), Protected == TArray<uint64>{SharedKey});
		if (!Submit(OwnerA, Request, EStatus::Pending, NewKey))
		{
			return Finish();
		}
		Test.TestTrue(TEXT("Same logical tile in new terrain gets a new key"), NewKey != SharedKey);
		Stage = EStage::ReplacementReady;
		return false;
	}

	bool CheckReplacement()
	{
		FTilePtr Tile;
		const FVoxelLandNavigationTileResult Result = Terrain->GetNavigationTile(NewKey, Tile);
		if (Result.Status == EStatus::Pending)
		{
			return false;
		}
		if (RequireStatus(TEXT("Re-requested destination tile reaches Ready"), Result, EStatus::Ready)
			&& Test.TestTrue(TEXT("Replacement and retained original geometry are readable"),
				Tile.IsValid() && !Tile->VerticesQ.IsEmpty() && !SharedGeometry->VerticesQ.IsEmpty()))
		{
			const double OldHeight =
				SharedGeometry->Layout.GetLogicalOriginCm().Z + SharedGeometry->GetLocalVertexCm(0).Z;
			const double NewHeight = Tile->Layout.GetLogicalOriginCm().Z + Tile->GetLocalVertexCm(0).Z;
			Test.TestTrue(TEXT("New tile observes the new surface while the old immutable handle remains unchanged"),
				FMath::IsNearlyEqual(OldHeight, 25.0, 0.1) && FMath::IsNearlyEqual(NewHeight, 75.0, 0.1)
					&& Tile->GeometryHash != SharedGeometry->GeometryHash);
		}
		FVoxelLandFieldStreamingStats Field;
		Test.TestTrue(TEXT("Navigation ran with data-only terrain and no rendering demand"),
			Terrain->GetFieldStreamingStats(Field) && Field.bDataOnly && Field.RenderDemandedChunks == 0
				&& Field.PublishedClipmapLeaves == 0);
		Terrain->ReleaseNavigationDemand(OwnerA);
		return StartFiniteEdges();
	}

	bool StartFiniteEdges()
	{
		// The authored height rectangle is [-256, 256]; its first and last chunk cannot supply halos.
		FVoxelLandNavigationTileRequest NearMin = Request;
		NearMin.Tile = FIntPoint::ZeroValue;
		NearMin.GridOrigin = FInt64Point(-240, -8);
		NearMin.TileSizeCells = 32;
		NearMin.SampleLOD = 1;
		FVoxelLandNavigationTileRequest NearMax = NearMin;
		NearMax.GridOrigin.X = 208;
		const FVoxelLandNavigationTileRequest Edges[] = {NearMin, NearMax};
		if (!RequireStatus(TEXT("Clipped LOD 1 edge tiles acquire valid source leases"),
				Terrain->UpdateNavigationDemand(OwnerA, Edges, EdgeKeys), EStatus::Pending)
			|| !Test.TestEqual(TEXT("Two clipped edge tiles are requested"), EdgeKeys.Num(), 2))
		{
			return Finish();
		}
		FVoxelLandNavigationTileRequest Exterior = NearMin;
		Exterior.GridOrigin.X = -256;
		TArray<uint64> Previous = EdgeKeys;
		RequireStatus(TEXT("A tile in the unsupported outer height column is outside the completed domain"),
			Terrain->UpdateNavigationDemand(OwnerA, MakeArrayView(&Exterior, 1), Previous), EStatus::OutsideDomain);
		Test.TestTrue(TEXT("Exterior admission preserves both accepted edge tiles"), Previous == EdgeKeys);
		Stage = EStage::FiniteEdges;
		return false;
	}

	bool CheckFiniteEdges()
	{
		FTilePtr NearMin;
		FTilePtr NearMax;
		const FVoxelLandNavigationTileResult MinResult = Terrain->GetNavigationTile(EdgeKeys[0], NearMin);
		const FVoxelLandNavigationTileResult MaxResult = Terrain->GetNavigationTile(EdgeKeys[1], NearMax);
		if (MinResult.Status == EStatus::Pending || MaxResult.Status == EStatus::Pending)
		{
			return false;
		}
		if (RequireStatus(TEXT("The clipped minimum edge yields geometry"), MinResult, EStatus::Ready)
			&& RequireStatus(TEXT("The clipped maximum edge yields geometry"), MaxResult, EStatus::Ready)
			&& Test.TestTrue(
				TEXT("Both clipped LOD 1 edge tiles publish geometry"), NearMin.IsValid() && NearMax.IsValid()))
		{
			Test.TestTrue(TEXT("Edge clipping excludes the unsupported outer columns and keeps the nominal tile grid"),
				NearMin->Layout.SampleStride == 2 && NearMax->Layout.SampleStride == 2
					&& NearMin->Layout.CoreBounds.Min.X == -224 && NearMin->Layout.NominalCoreBounds.Min.X == -240
					&& NearMax->Layout.CoreBounds.Max.X == 224 && NearMax->Layout.NominalCoreBounds.Max.X == 240);
		}
		Terrain->ReleaseNavigationDemand(OwnerA);
		return Finish();
	}

	bool Finish()
	{
		if (Terrain)
		{
			Terrain->Shutdown();
		}
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		World->RemoveFromRoot();
		return true;
	}

	FAutomationTestBase& Test;
	TStrongObjectPtr<UVoxelLandWorldConfig> FirstConfig;
	TStrongObjectPtr<UVoxelLandWorldConfig> NextConfig;
	UWorld* World = nullptr;
	AVoxelLandWorld* Terrain = nullptr;
	const FGuid OwnerA = FGuid::NewGuid();
	const FGuid OwnerB = FGuid::NewGuid();
	const FGuid CollisionConsumer = FGuid::NewGuid();
	FVoxelLandNavigationTileRequest Request;
	FTilePtr SharedGeometry;
	uint64 SharedKey = 0;
	uint64 CancelledKey = 0;
	uint64 ReplacementPendingKey = 0;
	uint64 NewKey = 0;
	TArray<uint64> EdgeKeys;
	const double Deadline = FPlatformTime::Seconds() + 40.0;
	EStage Stage = EStage::FirstTerrain;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLandNavigationDemandTest, "VoxelLand.Navigation.Demand",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLandNavigationDemandTest::RunTest(const FString&)
{
	if (!TestNotNull(TEXT("Engine is available"), GEngine))
	{
		return false;
	}
	const TSharedRef<FVoxelLandNavigationDemandCommand> Command = MakeShared<FVoxelLandNavigationDemandCommand>(*this);
	if (!Command->Begin())
	{
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(Command);
	return true;
}

#endif
