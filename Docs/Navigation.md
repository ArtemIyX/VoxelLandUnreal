# Surface navigation

VoxelLand exports completed terrain as immutable, indexed CPU triangles. The host owns navigation demand, path queries, and agent movement. Use the public C++ API with a custom consumer or install the optional [VoxelLand Recast companion](../Extras/VoxelLandRecast/README.md).

## Request and read tiles

1. Wait for the terrain world initialized through World Config or a world descriptor to have canonical generation evidence. Use a stable consumer GUID for the host's current corridor or demand group.
2. Pick a logical XY tile grid, vertical bounds, border, and sample LOD. `FVoxelLandNavigationTileRequest` expresses these quantities in completed LOD 0 cells. LOD 1 uses every second sample. Keep one sample LOD within a connected local navigation area. Choose a smaller LOD where narrow gaps, ledges, or corridors affect movement.
3. Submit the entire desired set. Keep tiles under currently usable paths until their replacements are ready. Requests at the edge are clipped to the caller's finite zone and known completed terrain domain. Finite Height world limits reserve generation halos and configured filter margins. A generated empty tile and an unavailable tile have different statuses.
4. Read each accepted key with `GetNavigationTile`. Geometry remains in logical coordinates under rebasing. Convert from tile-local centimeters using `Layout.GetLogicalOriginCm()` and apply the current world origin at the consumer boundary. The first `CoreIndexCount` indices describe owned triangles. Include remaining border triangles when rasterizing a padded tile.
5. Replace or release the consumer's request set as the route advances. A generation replacement retires old demand and cancels publication for it. Discard obsolete backend tiles, pending products, and held geometry references with the corresponding world.

```cpp
#include "Data/Navigation/VoxelLandNavigationTileGeometry.h"
#include "Data/Navigation/VoxelLandNavigationTileResult.h"
#include "World/VoxelLandWorld.h"

// Keep ConsumerId and the returned content keys for subsequent updates.
FVoxelLandNavigationTileRequest Tile;
Tile.Tile = FIntPoint(0, 0);
Tile.SampleLOD = 1;
Tile.BorderCells = 4;

TArray<uint64> Keys;
const FVoxelLandNavigationTileResult Update = Terrain.UpdateNavigationDemand(ConsumerId, MakeArrayView(&Tile, 1), Keys);

// Later, once the accepted tile key is available.
if ((Update.Status == EVoxelLandNavigationTileStatus::Pending
        || Update.Status == EVoxelLandNavigationTileStatus::Ready)
    && Keys.Num() == 1)
{
    TSharedPtr<const FVoxelLandNavigationTileGeometry, ESPMode::ThreadSafe> Geometry;
    const FVoxelLandNavigationTileResult Read = Terrain.GetNavigationTile(Keys[0], Geometry);
    if (Read.Status == EVoxelLandNavigationTileStatus::Ready && Geometry)
    {
        // Hand Geometry to the host's navigation builder.
    }
}

// When the host retires the corridor.
Terrain.ReleaseNavigationDemand(ConsumerId);
```

Demand replacement is transactional. Capacity refusal leaves the previous set in place. Replacing it may temporarily need both old and new source pins. On backpressure, narrow lookahead or retire the portion that the host no longer needs before retrying. The runtime caps four consumers, eight tiles per consumer, eight outstanding source leases, 64 source chunks per tile lease, and two extraction jobs process-wide. The 64 MiB geometry limit applies to the runtime cache. A caller holding shared geometry or backend tiles owns that memory separately. `GetNavigationStats` exposes the active demand, job, cache, cancellation, and refusal totals.

## Plan and refine routes

`FVoxelLandNavigationCoarseRouter::SampleTile` derives a surface anchor for a completed tile. Pass a bounded window of these anchors to `Route`. Missing entries are pending. A completed tile with no anchor is known blocked for this graph. An optional finite domain bounds the entire zone.

The cost overload receives each candidate edge and its base cost. Use a road spline or area lookup captured in immutable host data to return a finite nonnegative cost or omit the edge. Increment the request's cost revision when the cost data changes. Coarse routes guide tile demand. Validate the local segment with the chosen backend before movement. Prefetch ahead, keep the verified corridor available while moving, and hold at its last verified point until the next local segment is ready.

`FVoxelLandNavigationTraversal::Collect` reads an immutable tile export and returns stable logical anchors for directional drop and climb candidates. It uses an aligned probe spacing, a configurable rise range, and a candidate budget. Give the input tile enough padding for one probe step. Pass candidates to the host for movement validation and activation.

## Reference verification

From the example project directory, set the UE 5.7 installation path and build the ordinary project before making the command-line companion build.

```powershell
$engine = 'C:/Program Files/Epic Games/UE_5.7'
$project = (Resolve-Path ./VoxelLandExample.uproject).Path
$companion = (Resolve-Path ./Plugins/VoxelLand/Extras/VoxelLandRecast).Path
$adapter = Join-Path $companion 'VoxelLandRecast.uplugin'

& "$engine/Engine/Build/BatchFiles/Build.bat" VoxelLandExampleEditor Win64 Development "-Project=$project" -WaitMutex
& "$engine/Engine/Build/BatchFiles/Build.bat" VoxelLandExampleEditor Win64 Development "-Project=$project" -WaitMutex -NoUBTMakefiles "-Plugin=$adapter"
python "$companion/TestNavigation.py" --engine "$engine" --project "$project" --tests VoxelLand.Navigation.Recast+VoxelLand.Navigation.Demand
python "$companion/TestNavigation.py" --engine "$engine" --project "$project" --without-recast
```

The script prints the automation log directory and writes an Unreal Insights trace and timing CSV. Add `--editor` for an offscreen editor run. The runtime profile filter above excludes synchronous stress tests that build terrain fixtures inside an automation tick.

For a cooked Game, install the companion as a sibling plugin under the project's `Plugins` folder, enable it in the project, and package normally. Open a Development package with `-nullrhi -ExecCmds="Automation RunTests VoxelLand.Navigation.Recast" -TestExit="Automation Test Queue Empty"` to run its runtime fixtures.
