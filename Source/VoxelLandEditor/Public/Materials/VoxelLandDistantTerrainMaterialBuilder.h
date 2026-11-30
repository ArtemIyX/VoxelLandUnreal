#pragma once

#include "CoreMinimal.h"

class UMaterial;

class VOXELLANDEDITOR_API FVoxelLandDistantTerrainMaterialBuilder final
{
public:
	[[nodiscard]] static UMaterial* CreateSharedMaster();
	[[nodiscard]] static UMaterial* Build(UObject& Outer, FName Name);

private:
	static void BuildExpressions(UMaterial& Material);
};
