#include "VoxelLandDistantStreamCacheEntry.h"

int64 FVoxelLandDistantStreamCacheEntry::GetAllocatedSize() const
{
	int64 Bytes = 0;
	if (Geometry)
	{
		Bytes += sizeof(*Geometry);
		Bytes += Geometry->AxisX.GetAllocatedSize() + Geometry->AxisY.GetAllocatedSize();
		Bytes += Geometry->HeightsQ8.GetAllocatedSize() + Geometry->EncodedHeights.GetAllocatedSize();
		Bytes += Geometry->Normals.GetAllocatedSize() + Geometry->Rim.GetAllocatedSize();
	}
	if (Appearance)
	{
		Bytes += sizeof(*Appearance) + Appearance->Page.GetAllocatedSize() + Appearance->Rim.GetAllocatedSize();
		Bytes += Appearance->MacroColors.GetAllocatedSize();
	}
	return Bytes;
}
