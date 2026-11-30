#if !UE_SERVER && !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
#include "VoxelLandDistantRenderSink.h"

#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "World/VoxelLandWorld.h"

namespace
{
TAutoConsoleVariable<int32> GDistantTerrainDebug(TEXT("voxel.Distant.Debug"), 0,
	TEXT("0: off. 1: tile bounds by ring, with white for staged. ") TEXT(
		"2: projected coverage, with green for foreground, yellow for overlap, cyan for far only and red for missing."));

constexpr float DrawIntervalSeconds = 0.25f;
}

void FVoxelLandDistantRenderSink::DrawDiagnostics(const FVector& LogicalView)
{
	const int32 Mode = GDistantTerrainDebug.GetValueOnGameThread();
	if (Mode != 1 && Mode != 2)
	{
		return;
	}

	AVoxelLandWorld* Actor = Owner.Get();
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World || World->GetTimeSeconds() < NextDebugDrawSeconds)
	{
		return;
	}
	NextDebugDrawSeconds = World->GetTimeSeconds() + DrawIntervalSeconds;
	const FVector WorldOrigin(World->OriginLocation);

	if (Mode == 1)
	{
		const FColor RingColors[] = {FColor::Green, FColor::Cyan, FColor::Orange, FColor::Magenta};
		for (const TPair<uint64, FVoxelLandDistantRenderPage>& Pair : Staged)
		{
			const FVoxelLandDistantTileGeometry& Tile = *Pair.Value.Geometry;
			const FVector Min(Tile.AxisX[1], Tile.AxisY[1], Tile.MinHeightCm);
			const FVector Max(Tile.AxisX[Tile.AxisX.Num() - 2], Tile.AxisY[Tile.AxisY.Num() - 2], Tile.MaxHeightCm);
			FColor Color = RingColors[FMath::Min<int32>(Tile.Request.Key.Lod, UE_ARRAY_COUNT(RingColors) - 1)];
			if (!Visible.Contains(Pair.Key))
			{
				Color = FColor::White;
			}
			DrawDebugBox(
				World, (Min + Max) * 0.5 - WorldOrigin, (Max - Min) * 0.5, Color, false, DrawIntervalSeconds, 0, 4.0f);
		}
		return;
	}

	if (!DebugCoverage)
	{
		return;
	}

	const FVoxelLandDistantCoverageSnapshot& Snapshot = *DebugCoverage;
	const int32 Step =
		FMath::Max(1, FMath::DivideAndRoundUp(FMath::Max(Snapshot.Page.Size.X, Snapshot.Page.Size.Y), 40));
	for (int32 Y = 0; Y < Snapshot.Page.Size.Y; Y += Step)
	{
		for (int32 X = 0; X < Snapshot.Page.Size.X; X += Step)
		{
			const FColor Cell = Snapshot.Page.Cells[Y * Snapshot.Page.Size.X + X];
			FColor Color = FColor::Red;
			if (Cell.B && Cell.A && Cell.R > 0 && Cell.R < 255)
			{
				Color = FColor::Yellow;
			}
			else if (Cell.B && (!Cell.A || Cell.R == 255))
			{
				Color = FColor::Green;
			}
			else if (Cell.A)
			{
				Color = FColor::Cyan;
			}
			const FVector2D XY =
				Snapshot.Frame.LogicalOriginCm + FVector2D(X + 0.5, Y + 0.5) * Snapshot.Frame.CellSizeCm;
			DrawDebugPoint(
				World, FVector(XY, LogicalView.Z + 2000.0) - WorldOrigin, 8.0f, Color, false, DrawIntervalSeconds);
		}
	}
}
#endif
