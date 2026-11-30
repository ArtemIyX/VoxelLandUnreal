#include "Protocol/VoxelLandSpawnTicket.h"

#include "Data/World/Initialization/VoxelLandWorldDescriptor.h"

bool FVoxelLandSpawnTicket::IsValid() const
{
	return TicketId.IsValid() && WorldInstanceId.IsValid() && Generation != 0 && Revision != 0 && Probe.IsValid();
}

bool FVoxelLandSpawnTicket::Matches(const FVoxelLandWorldDescriptor& Descriptor) const
{
	return IsValid() && WorldInstanceId == Descriptor.WorldInstanceId && Generation == Descriptor.Generation;
}
