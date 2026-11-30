#include "VoxelLandDistantStreamJob.h"

#include "Data/Meshing/VoxelLandMaterialAppearance.h"
#include "Generation/DistantTerrain/VoxelLandDistantTileBuilder.h"
#include "Generation/Field/VoxelLandGenerator.h"
#include "Generation/Terrain/Heightfield/VoxelLandHeightGrid.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

void FVoxelLandDistantStreamJob::Run()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLand_M17BuildDistantTile);
	const TFunction<bool()> IsCancelled = [this] {
		return bCancelled.Load();
	};
	if (IsCancelled())
	{
		return;
	}

	if (!Geometry)
	{
		GeometryError = FiniteGrid
						  ? FVoxelLandDistantTileBuilder::BuildFinite(Request, *FiniteGrid, Geometry, IsCancelled)
						  : FVoxelLandDistantTileBuilder::BuildInfinite(Request, *Generator, Geometry, IsCancelled);
	}
	if (!GeometryError && Geometry && !IsCancelled())
	{
		AppearanceError = FVoxelLandDistantTileBuilder::BuildAppearance(
			Geometry, *AppearanceSource, AppearanceRevision, Appearance, IsCancelled);
	}
}
