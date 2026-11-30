#pragma once

class UMaterial;

class FVoxelLandTerrainHandoffMaterialBuilder final
{
public:
	static void ConnectOpacityMask(UMaterial& Material, bool bIsForeground);
};
