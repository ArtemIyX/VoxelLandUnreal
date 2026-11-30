#include "World/VoxelLandWorld.h"

#include "../VoxelLandWorldCoordinates.h"
#include "Data/Meshing/VoxelLandMeshData.h"
#include "Data/World/Streaming/VoxelLandWorldState.h"
#include "Generation/Collision/VoxelLandCollisionField.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "World/Collision/VoxelLandCollisionWorldView.h"
#include "Engine/World.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace VoxelLandWorldCollision
{
constexpr int32 MaxConsumers = 16;
constexpr int32 MaxLeasedKeys = 512;

bool ContainsKey(const TSet<FVoxelLandChunkKey>* Keys, const FVoxelLandChunkKey& Key)
{
	return Keys && Keys->Contains(Key);
}

int64 DistanceTo(const FIntVector& A, const FIntVector& B)
{
	return FMath::Abs(int64(A.X) - B.X) + FMath::Abs(int64(A.Y) - B.Y) + FMath::Abs(int64(A.Z) - B.Z);
}

void SortEvictionKeys(TArray<FVoxelLandChunkKey>& Keys, const FIntVector& Camera)
{
	Keys.Sort([Camera](const FVoxelLandChunkKey& A, const FVoxelLandChunkKey& B) {
		const int64 DistanceA = DistanceTo(A.Coordinate, Camera);
		const int64 DistanceB = DistanceTo(B.Coordinate, Camera);
		if (DistanceA != DistanceB)
		{
			return DistanceA > DistanceB;
		}
		return A.Coordinate.X != B.Coordinate.X ? A.Coordinate.X < B.Coordinate.X
			 : A.Coordinate.Y != B.Coordinate.Y ? A.Coordinate.Y < B.Coordinate.Y
												: A.Coordinate.Z < B.Coordinate.Z;
	});
}
}

bool AVoxelLandWorld::CanRequestChunk(const FVoxelLandChunkKey& Key, bool bLogRejection) const
{
	if (!State || Key.LOD != 0 || !State->Generator->IncludesChunk(Key)
		|| !VoxelLandMeshCoordinates::IsKeyInPrecisionRange(
			Key.Coordinate, State->Generator->GetProfile().VoxelSizeCm, State->Generator->IsM4Unlimited()))
	{
		return false;
	}
	if (const FVoxelLandError DemandError = State->Generator->ValidateM4ChunkDemand(Key))
	{
		if (bLogRejection)
		{
			UE_LOG(LogTemp, Warning, TEXT("VoxelLand rejected chunk (%d,%d,%d): %s"), Key.Coordinate.X,
				Key.Coordinate.Y, Key.Coordinate.Z, *DemandError.Message);
		}
		return false;
	}
	return true;
}

bool AVoxelLandWorld::UpdateCollisionDemand(const FGuid& ConsumerId, TConstArrayView<FVoxelLandChunkKey> Keys)
{
	return UpdateCollisionDemandInternal(ConsumerId, Keys, true);
}

bool AVoxelLandWorld::UpdateCollisionDemandInternal(
	const FGuid& ConsumerId, TConstArrayView<FVoxelLandChunkKey> Keys, bool bAllowEviction)
{
	using namespace VoxelLandWorldCollision;
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_UpdateCollisionDemand);
	if (!State || !ConsumerId.IsValid() || Keys.Num() > MaxCollisionKeysPerConsumer)
	{
		return false;
	}
	const TSet<FVoxelLandChunkKey>* Previous = State->CollisionLeases.Find(ConsumerId);
	if (!Previous && State->CollisionLeases.Num() >= MaxConsumers)
	{
		return false;
	}
	TSet<FVoxelLandChunkKey> Desired;
	Desired.Reserve(Keys.Num());
	int32 AddedRecords = 0;
	bool bChanged = Previous == nullptr;
	for (const FVoxelLandChunkKey& Key : Keys)
	{
		if (Desired.Contains(Key))
		{
			continue;
		}
		Desired.Add(Key);
		if (!ContainsKey(Previous, Key))
		{
			if (!CanRequestChunk(Key))
			{
				return false;
			}
			AddedRecords += State->Records.Contains(Key) ? 0 : 1;
			bChanged = true;
		}
	}
	if (!bChanged && Previous->Num() == Desired.Num())
	{
		return true;
	}

	const int32 Limit = FMath::Clamp(MaxResidentChunks, 1, FVoxelLandWorldState::MaxRecords);
	const int32 EvictionCount = FMath::Max(0, State->Records.Num() + AddedRecords - Limit);
	if (EvictionCount != 0 && !bAllowEviction)
	{
		return false;
	}
	TArray<FVoxelLandChunkKey> Evictions;
	int32 LeasedKeys = AddedRecords;
	for (const TPair<FVoxelLandChunkKey, VoxelLandWorldPrivate::FRecord>& Entry : State->Records)
	{
		const int32 OtherOwners = Entry.Value.CollisionOwners - int32(ContainsKey(Previous, Entry.Key));
		const bool bDesired = Desired.Contains(Entry.Key);
		if (OtherOwners > 0 || bDesired)
		{
			++LeasedKeys;
		}
		else if (EvictionCount > 0 && !Entry.Value.bExplicit)
		{
			Evictions.Add(Entry.Key);
		}
	}
	if (LeasedKeys > MaxLeasedKeys || EvictionCount > Evictions.Num())
	{
		return false;
	}

	if (EvictionCount > 0)
	{
		SortEvictionKeys(Evictions, State->CameraChunk);
	}
	const uint64 Epoch = ConfigurationEpoch;
	ReleaseCollisionDemand(ConsumerId);
	for (int32 Index = 0; Index < EvictionCount; ++Index)
	{
		RetireChunk(Evictions[Index]);
		if (!State || ConfigurationEpoch != Epoch || State->CollisionLeases.Contains(ConsumerId))
		{
			return false;
		}
	}
	for (const FVoxelLandChunkKey& Key : Desired)
	{
		VoxelLandWorldPrivate::FRecord& Record = State->Records.FindOrAdd(Key);
		++Record.CollisionOwners;
		if (!Record.Data && !Record.bRunning && !Record.bFailed)
		{
			Record.bQueued = true;
		}
	}
	State->CollisionLeases.Add(ConsumerId, MoveTemp(Desired));
	State->bDemandComplete = false;
	return true;
}

bool AVoxelLandWorld::UpdateCollisionDemandForBounds(const FGuid& ConsumerId, const FBox& LocalBounds)
{
	TArray<FVoxelLandChunkKey> Keys;
	return CollectCollisionDemandKeys(LocalBounds, Keys) && UpdateCollisionDemand(ConsumerId, Keys);
}

bool AVoxelLandWorld::CollectCollisionDemandKeys(const FBox& LocalBounds, TArray<FVoxelLandChunkKey>& Out) const
{
	using namespace VoxelLandWorldCollision;
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	if (!State || !World || !LocalBounds.IsValid || LocalBounds.Min.X > LocalBounds.Max.X
		|| LocalBounds.Min.Y > LocalBounds.Max.Y || LocalBounds.Min.Z > LocalBounds.Max.Z)
	{
		return false;
	}
	FVector MinLogical;
	FVector MaxLogical;
	if (!VoxelLandWorldCoordinates::ToGlobal(LocalBounds.Min, World->OriginLocation, MinLogical)
		|| !VoxelLandWorldCoordinates::ToGlobal(LocalBounds.Max, World->OriginLocation, MaxLogical))
	{
		return false;
	}

	return CollectLogicalCollisionDemandKeys(FBox(MinLogical, MaxLogical), Out);
}

bool AVoxelLandWorld::CollectCollisionFootprintKeys(const FBox& LogicalBounds, TArray<FVoxelLandChunkKey>& Out) const
{
	TArray<FVoxelLandChunkKey> Keys;
	if (!CollectLogicalCollisionDemandKeys(LogicalBounds, Keys) || Keys.IsEmpty())
	{
		return false;
	}
	for (const FVoxelLandChunkKey& Key : Keys)
	{
		if (!CanRequestChunk(Key))
		{
			return false;
		}
	}
	Out = MoveTemp(Keys);
	return true;
}

bool AVoxelLandWorld::CollectLogicalCollisionDemandKeys(
	const FBox& LogicalBounds, TArray<FVoxelLandChunkKey>& Out) const
{
	using namespace VoxelLandWorldCollision;
	check(IsInGameThread());
	if (!State || !LogicalBounds.IsValid || LogicalBounds.Min.X > LogicalBounds.Max.X
		|| LogicalBounds.Min.Y > LogicalBounds.Max.Y || LogicalBounds.Min.Z > LogicalBounds.Max.Z)
	{
		return false;
	}

	const TOptional<FVoxelLandDensityBounds>& FiniteBounds = State->Generator->GetDirectDensityBounds();
	const FVoxelLandCollisionField Coordinates(State->Generator->GetProfile().VoxelSizeCm, {}, FiniteBounds);
	FInt64Vector MinCell;
	FInt64Vector MaxCell;
	if (!Coordinates.TryGetCell(LogicalBounds.Min, MinCell) || !Coordinates.TryGetCell(LogicalBounds.Max, MaxCell))
	{
		return false;
	}
	// The sweep can include both cells touching an AABB endpoint after numerical padding.
	MinCell -= FInt64Vector(1);
	MaxCell += FInt64Vector(1);
	if (FiniteBounds)
	{
		constexpr int64 Cells = FVoxelLandChunkData::Cells;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int64 FirstBoundaryCell = int64(FiniteBounds->MinChunk[Axis]) * Cells - 1;
			const int64 LastBoundaryCell = int64(FiniteBounds->MaxChunkExclusive[Axis]) * Cells;
			MinCell[Axis] = FMath::Max(MinCell[Axis], FirstBoundaryCell);
			MaxCell[Axis] = FMath::Min(MaxCell[Axis], LastBoundaryCell);
			if (MinCell[Axis] > MaxCell[Axis])
			{
				Out.Reset();
				return true;
			}
		}
	}
	TOptional<FVoxelLandChunkKey> FirstKey;
	TOptional<FVoxelLandChunkKey> LastKey;
	if (!Coordinates.TryGetCellDependency(MinCell, FirstKey) || !Coordinates.TryGetCellDependency(MaxCell, LastKey)
		|| !FirstKey || !LastKey)
	{
		return false;
	}

	int32 Count = 1;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		const int64 Span = int64(LastKey->Coordinate[Axis]) - FirstKey->Coordinate[Axis] + 1;
		if (Span <= 0 || Span > MaxCollisionKeysPerConsumer / Count)
		{
			return false;
		}
		Count *= static_cast<int32>(Span);
	}
	TArray<FVoxelLandChunkKey> Keys;
	Keys.Reserve(Count);
	for (int64 Z = FirstKey->Coordinate.Z; Z <= LastKey->Coordinate.Z; ++Z)
	{
		for (int64 Y = FirstKey->Coordinate.Y; Y <= LastKey->Coordinate.Y; ++Y)
		{
			for (int64 X = FirstKey->Coordinate.X; X <= LastKey->Coordinate.X; ++X)
			{
				FVoxelLandChunkKey& Key = Keys.AddDefaulted_GetRef();
				Key.Coordinate = FIntVector(static_cast<int32>(X), static_cast<int32>(Y), static_cast<int32>(Z));
			}
		}
	}
	Out = MoveTemp(Keys);
	return true;
}

bool AVoxelLandWorld::TryGetLogicalChunk(const FVector& LocalPosition, FIntVector& Out) const
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	FVector Logical;
	return State && World && VoxelLandWorldCoordinates::ToGlobal(LocalPosition, World->OriginLocation, Logical)
		&& VoxelLandWorldCoordinates::TryGetChunk(
			Logical, FVoxelLandChunkData::Cells * State->Generator->GetProfile().VoxelSizeCm, Out);
}

bool AVoxelLandWorld::CollectCollisionBubbleKeys(const FIntVector& LogicalCenter, TArray<FVoxelLandChunkKey>& Out) const
{
	check(IsInGameThread());
	if (!State)
	{
		return false;
	}
	constexpr int32 Radius = 1;
	constexpr int32 Width = Radius * 2 + 1;
	TArray<FVoxelLandChunkKey> Keys;
	Keys.Reserve(Width * Width * Width);
	for (int64 Z = int64(LogicalCenter.Z) - Radius; Z <= int64(LogicalCenter.Z) + Radius; ++Z)
	{
		for (int64 Y = int64(LogicalCenter.Y) - Radius; Y <= int64(LogicalCenter.Y) + Radius; ++Y)
		{
			for (int64 X = int64(LogicalCenter.X) - Radius; X <= int64(LogicalCenter.X) + Radius; ++X)
			{
				if (FMath::Min3(X, Y, Z) < MIN_int32 || FMath::Max3(X, Y, Z) > MAX_int32)
				{
					continue;
				}
				const FVoxelLandChunkKey Key{
					FIntVector(static_cast<int32>(X), static_cast<int32>(Y), static_cast<int32>(Z)), 0};
				if (CanRequestChunk(Key))
				{
					Keys.Add(Key);
				}
			}
		}
	}
	if (Keys.IsEmpty())
	{
		return false;
	}
	Out = MoveTemp(Keys);
	return true;
}

bool AVoxelLandWorld::GetTerrainPlacementGrid(double& OutChunkSizeCm, uint64& OutEpoch) const
{
	check(IsInGameThread());
	if (!State)
	{
		return false;
	}
	OutChunkSizeCm = FVoxelLandChunkData::Cells * State->Generator->GetProfile().VoxelSizeCm;
	OutEpoch = ConfigurationEpoch;
	return true;
}

bool AVoxelLandWorld::CollectTerrainPlacementKeys(const FBox& LocalBounds, TArray<FVoxelLandChunkKey>& Out) const
{
	if (!CollectCollisionDemandKeys(LocalBounds, Out))
	{
		return false;
	}
	Out.RemoveAll([this](const FVoxelLandChunkKey& Key) { return !CanRequestChunk(Key); });
	return true;
}

bool AVoxelLandWorld::GetTerminalTerrainPlacementError(const FIntVector Coordinate, FString& OutError) const
{
	check(IsInGameThread());
	if (!State)
	{
		return false;
	}
	const FVoxelLandChunkKey Key{Coordinate, 0};
	const VoxelLandWorldPrivate::FRecord* Record = State->Records.Find(Key);
	if (!Record || Record->Data || !Record->bFailed
		|| Record->CollisionRetries < VoxelLandWorldPrivate::FRecord::MaxCollisionRetries)
	{
		return false;
	}
	OutError = Record->Error;
	return true;
}

void AVoxelLandWorld::ReleaseCollisionDemand(const FGuid& ConsumerId)
{
	check(IsInGameThread());
	TSet<FVoxelLandChunkKey> Previous;
	if (!State || !State->CollisionLeases.RemoveAndCopyValue(ConsumerId, Previous))
	{
		return;
	}
	for (const FVoxelLandChunkKey& Key : Previous)
	{
		VoxelLandWorldPrivate::FRecord& Record = State->Records.FindChecked(Key);
		check(Record.CollisionOwners > 0);
		--Record.CollisionOwners;
	}
	State->bDemandComplete = false;
}

bool AVoxelLandWorld::CaptureCollisionView(const FGuid& ConsumerId, FVoxelLandCollisionWorldView& Out) const
{
	return CaptureCollisionViewInternal(ConsumerId, Out, false) == EVoxelLandCollisionFootprintReadiness::Ready;
}

EVoxelLandCollisionFootprintReadiness AVoxelLandWorld::CaptureCompleteCollisionView(
	const FGuid& ConsumerId, FVoxelLandCollisionWorldView& Out) const
{
	return CaptureCollisionViewInternal(ConsumerId, Out, true);
}

EVoxelLandCollisionFootprintReadiness AVoxelLandWorld::CaptureCollisionViewInternal(
	const FGuid& ConsumerId, FVoxelLandCollisionWorldView& Out, bool bRequireComplete) const
{
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_CaptureCollisionView);
	const UWorld* World = GetWorld();
	const TSet<FVoxelLandChunkKey>* Keys = State ? State->CollisionLeases.Find(ConsumerId) : nullptr;
	if (!World || !Keys || (bRequireComplete && Keys->IsEmpty()))
	{
		return EVoxelLandCollisionFootprintReadiness::MissingLease;
	}
	if (bRequireComplete)
	{
		bool bHasPending = false;
		for (const FVoxelLandChunkKey& Key : *Keys)
		{
			const VoxelLandWorldPrivate::FRecord& Record = State->Records.FindChecked(Key);
			if (Key.LOD != 0
				|| (Record.Data
					&& (Record.Data->Key != Key || Record.Data->Density.Num() != FVoxelLandChunkData::SampleCount))
				|| (!Record.Data && Record.bFailed
					&& Record.CollisionRetries >= VoxelLandWorldPrivate::FRecord::MaxCollisionRetries))
			{
				return EVoxelLandCollisionFootprintReadiness::Failed;
			}
			bHasPending |= !Record.Data.IsValid();
		}
		if (bHasPending)
		{
			return EVoxelLandCollisionFootprintReadiness::Pending;
		}
	}
	FVoxelLandCollisionField::FChunkMap Chunks;
	Chunks.Reserve(Keys->Num());
	for (const FVoxelLandChunkKey& Key : *Keys)
	{
		const VoxelLandWorldPrivate::FRecord& Record = State->Records.FindChecked(Key);
		if (Record.Data)
		{
			Chunks.Add(Key, Record.Data);
		}
	}
	FVoxelLandCollisionWorldView View;
	View.Field = MakeShared<FVoxelLandCollisionField, ESPMode::ThreadSafe>(
		State->Generator->GetProfile().VoxelSizeCm, MoveTemp(Chunks), State->Generator->GetDirectDensityBounds());
	View.OriginLocation = World->OriginLocation;
	View.WorldKey = FObjectKey(this);
	View.ConfigurationEpoch = ConfigurationEpoch;
	Out = MoveTemp(View);
	return EVoxelLandCollisionFootprintReadiness::Ready;
}

bool AVoxelLandWorld::IsCollisionViewCurrent(const FVoxelLandCollisionWorldView& View) const
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	return State && World && View.Field && View.WorldKey == FObjectKey(this)
		&& View.ConfigurationEpoch == ConfigurationEpoch && View.OriginLocation == World->OriginLocation;
}
