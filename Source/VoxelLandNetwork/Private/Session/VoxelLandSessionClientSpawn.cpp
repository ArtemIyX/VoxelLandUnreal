#include "Session/VoxelLandSessionSubsystem.h"

#include "Session/VoxelLandJoinEndpoint.h"
#include "Session/VoxelLandSpawnSolver.h"
#include "VoxelLandNetwork.h"
#include "World/Collision/VoxelLandCollisionWorldView.h"
#include "World/VoxelLandWorld.h"

void UVoxelLandSessionSubsystem::AdvanceClientSpawnReadiness()
{
	AVoxelLandWorld* Terrain = TerrainWorld.Get();
	AVoxelLandJoinEndpoint* Endpoint = ClientEndpoint.Get();
	if (!bUsesIris || !IsValid(Terrain) || !IsValid(Endpoint) || !ClientTicket.IsSet() || !DescriptorActor.IsValid())
	{
		ResetClientPreparation();
		return;
	}
	const TOptional<FVoxelLandWorldDescriptor> Descriptor = Terrain->GetAppliedWorldDescriptor();
	const FVoxelLandSpawnTicket Ticket = ClientTicket.GetValue();
	if (!Descriptor.IsSet() || !Ticket.Matches(Descriptor.GetValue()))
	{
		ResetClientPreparation();
		return;
	}
	const uint64 Serial = ActivationSerial;
	if (!ClientStartupLease.IsValid())
	{
		TArray<FVoxelLandChunkKey> Keys;
		if (!Terrain->CollectCollisionFootprintKeys(FVoxelLandSpawnSolver::GetLogicalBounds(Ticket.Probe), Keys))
		{
			RejectClientSpawn(EVoxelLandAdmissionCode::SpawnInvalid,
				TEXT("The assigned logical spawn probe has no supported client terrain footprint."));
			return;
		}
		const FGuid Lease = FGuid::NewGuid();
		const bool bHasLease = Terrain->UpdateCollisionDemand(Lease, Keys);
		if (!bSessionActive || ActivationSerial != Serial || TerrainWorld.Get() != Terrain || !ClientTicket.IsSet()
			|| !(ClientTicket.GetValue() == Ticket))
		{
			if (bHasLease && IsValid(Terrain))
			{
				Terrain->ReleaseCollisionDemand(Lease);
			}
			return;
		}
		if (!bHasLease)
		{
			RejectClientSpawn(
				EVoxelLandAdmissionCode::SpawnCapacity, TEXT("The client terrain budget refused the spawn footprint."));
			return;
		}
		ClientStartupLease = Lease;
	}

	FVoxelLandCollisionWorldView View;
	const EVoxelLandCollisionFootprintReadiness Readiness =
		Terrain->CaptureCompleteCollisionView(ClientStartupLease, View);
	if (Readiness == EVoxelLandCollisionFootprintReadiness::Pending)
	{
		return;
	}
	if (Readiness != EVoxelLandCollisionFootprintReadiness::Ready)
	{
		RejectClientSpawn(
			EVoxelLandAdmissionCode::SpawnInvalid, TEXT("The client could not complete the spawn footprint."));
		return;
	}
	if (!Terrain->IsCollisionViewCurrent(View))
	{
		return;
	}

	UE_LOG(LogVoxelLandNetwork, Log, TEXT("RemoteSpawnFootprintReady world=%s generation=%llu ticket=%s"),
		*Ticket.WorldInstanceId.ToString(), Ticket.Generation, *Ticket.TicketId.ToString());
	Endpoint->ServerAcknowledgePreparation(Ticket, Descriptor->ExpectedEvidence);
	if (bSessionActive && ActivationSerial == Serial && ClientTicket.IsSet() && ClientTicket.GetValue() == Ticket)
	{
		SetStatus(EVoxelLandAdmissionCode::TerrainPrepared);
	}
}

void UVoxelLandSessionSubsystem::RejectClientSpawn(EVoxelLandAdmissionCode Code, FString Message)
{
	const uint64 Serial = ActivationSerial;
	StopTerrain();
	if (bSessionActive && ActivationSerial == Serial)
	{
		SetStatus(Code, MoveTemp(Message));
	}
}
