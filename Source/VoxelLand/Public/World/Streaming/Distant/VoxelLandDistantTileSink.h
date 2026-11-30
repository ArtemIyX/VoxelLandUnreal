#pragma once

#include "CoreMinimal.h"
#include "Data/DistantTerrain/VoxelLandDistantTileAppearance.h"

// Game-thread interface. Implementations must not reenter the world while servicing these calls.
class VOXELLAND_API IVoxelLandDistantTileSink
{
public:
	virtual ~IVoxelLandDistantTileSink() = default;

	// Takes ownership of a staged page on success. A false return requests backpressure.
	virtual bool Stage(uint64 Page, const FVoxelLandDistantTileGeometry::FPtr& Geometry,
		const FVoxelLandDistantTileAppearance::FPtr& Appearance) = 0;

	// Atomically replaces the visible pages once all requested resources can draw.
	// A false return preserves the old visible pages.
	virtual bool Publish(TConstArrayView<uint64> Pages) = 0;

	// Releases staged or superseded pages after any renderer readers are done.
	virtual void Retire(uint64 Page) = 0;

	// Unconditionally hides and releases all pages. Used when detaching or tearing down.
	virtual void Reset() = 0;
};
