#pragma once

#include "CoreMinimal.h"
#include "Data/World/Initialization/VoxelLandGenerationEvidence.h"
#include "GameFramework/Actor.h"
#include "Protocol/VoxelLandSpawnTicket.h"
#include "VoxelLandJoinEndpoint.generated.h"

UCLASS(NotPlaceable, Transient)
class VOXELLANDNETWORK_API AVoxelLandJoinEndpoint final : public AActor
{
	GENERATED_BODY()

public:
	AVoxelLandJoinEndpoint();

	void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	bool AssignTicket(const FVoxelLandSpawnTicket& InTicket);
	const FVoxelLandSpawnTicket& GetTicket() const { return Ticket; }

	UFUNCTION(Server, Reliable)
	void ServerAcknowledgePreparation(
		const FVoxelLandSpawnTicket& Receipt, const FVoxelLandGenerationEvidence& Evidence);

protected:
	void PostInitializeComponents() override;
	void BeginPlay() override;
	void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	friend class UVoxelLandSessionSubsystem;

	UFUNCTION()
	void OnRep_Ticket();

	UPROPERTY(ReplicatedUsing = OnRep_Ticket)
	FVoxelLandSpawnTicket Ticket;
};
