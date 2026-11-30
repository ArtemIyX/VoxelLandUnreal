# VoxelLand Recast

Optional UE 5.7 runtime companion for VoxelLand surface navigation. It rasterizes the CPU geometry export and owns a tiled Detour navigation mesh per agent profile. The host queries logical routes through `FVoxelLandRecastSurface`.

## Enable it

Copy the entire `Extras/VoxelLandRecast` directory to `YourProject/Plugins/VoxelLandRecast`, alongside `YourProject/Plugins/VoxelLand`. Enable **VoxelLand Recast** under **Edit → Plugins** and rebuild the project. The companion depends on VoxelLand and UE's `Navmesh` module. Targets that enable the companion must compile Recast.

For development from the VoxelLand source checkout, pass the full path to this `.uplugin` in `-Plugin=<path>` on the UBT and editor command lines. Build the ordinary project target first so its core runtime DLLs are current. Then repeat the build with `-Plugin=<path> -NoUBTMakefiles` to link the companion. Add `-Plugin=<path> -EnablePlugins=VoxelLandRecast` to the editor launch. This allows the reference tests to opt in without changing the project's default plugin list.

## Consume terrain

1. The host chooses one local sample LOD for the area, tile dimensions, vertical window and padding, and submits desired tiles to `AVoxelLandWorld::UpdateNavigationDemand`. Keep the active travel corridor requested while prefetching.
2. Poll `GetNavigationTile` for each returned content key. A ready or ready-empty result provides immutable geometry. For Recast, the XY padding must cover `ceil(AgentRadius / RasterCellSize) + 3` raster cells on each side. Set the terrain padding for the widest supported profile. Choose a raster cell size that divides the logical tile size.
3. Configure a `FVoxelLandRecastProfile` for each host agent definition. `BuildTile` is CPU-only and can run on a worker using the immutable geometry. Keep backend build work bounded by the host's budget.
4. On the owning thread, initialize one `FVoxelLandRecastSurface` per profile from a tile's layout. Install only current products. Geometry with a different generation fingerprint, grid revision, or local LOD needs its own surface. After world replacement, discard pending products along with obsolete tile requests.
5. Query `FindPath` with logical positions and a projection extent appropriate for the agent. It returns a complete path only when the destination polygon is reachable. If needed data is still pending, retain the current corridor and hold at the last verified position before retrying.
6. Remove old backend tiles when no longer needed. Release VoxelLand demand when the host retires the corridor. The host owns memory held by its geometry references and its backend tiles.

The companion exposes adapter-owned Detour paths. Integration into a project's AI movement framework and dynamic obstacle policy is up to that project. Traversal candidates are descriptive data and can be passed to the host for movement validation.

## Verify

Run `VoxelLand.Navigation.Recast` under Unreal automation. The reference suite covers the narrow corridor profile check, tile removal and reinstall, and real finite Height exports across same-LOD seams at LOD 0 and LOD 1. See the [reference commands](../../Docs/Navigation.md#reference-verification) for headless runs and Unreal Insights.
