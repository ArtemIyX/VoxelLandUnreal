#pragma once

#include "UObject/ObjectKey.h"

struct FVoxelLandTravelFailureContext
{
	FObjectKey SourceWorld;
	FObjectKey DestinationWorld;
	FObjectKey CurrentWorld;
	FObjectKey SourceDriver;
	FObjectKey CurrentDriver;
};
