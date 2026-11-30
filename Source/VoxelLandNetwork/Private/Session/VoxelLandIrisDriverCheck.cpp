#include "VoxelLandIrisDriverCheck.h"

#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"

EVoxelLandIrisDriverState FVoxelLandIrisDriverCheck::Probe(const UWorld& World, FString& OutMessage)
{
	OutMessage.Reset();
	const UNetDriver* Driver = World.GetNetDriver();
	const ENetMode Mode = World.GetNetMode();
	if (Mode == NM_Standalone && Driver == nullptr && !World.URL.HasOption(TEXT("listen"))
		&& !IsRunningDedicatedServer())
	{
		return EVoxelLandIrisDriverState::Standalone;
	}
	if (!IsValid(Driver) || Driver->GetWorld() != &World || Driver->GetNetMode() == NM_Standalone)
	{
		return EVoxelLandIrisDriverState::Waiting;
	}
	// The pending client driver can still renegotiate the backend during the handshake.
	if (Mode == NM_Client
		&& (!Driver->ServerConnection || Driver->ServerConnection->GetConnectionState() != USOCK_Open))
	{
		return EVoxelLandIrisDriverState::Waiting;
	}
#if UE_WITH_IRIS
	if (Driver->GetNetTokenStore() == nullptr
		|| (Driver->IsUsingIrisReplication() && Driver->GetReplicationSystem() == nullptr))
	{
		return EVoxelLandIrisDriverState::Waiting;
	}
	if (Driver->IsUsingIrisReplication())
	{
		return EVoxelLandIrisDriverState::Iris;
	}
#endif
	OutMessage = FString::Printf(
		TEXT(
			"VoxelLand multiplayer requires Iris on the active gameplay NetDriver. "
			"Driver '%s' (%s, definition '%s') uses an unsupported backend. Enable Iris for this driver and restart the session."),
		*Driver->NetDriverName.ToString(), *Driver->GetClass()->GetName(),
		*Driver->GetNetDriverDefinition().ToString());
	return EVoxelLandIrisDriverState::Unsupported;
}
