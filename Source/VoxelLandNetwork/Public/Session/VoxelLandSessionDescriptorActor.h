#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Protocol/VoxelLandDescriptorEnvelope.h"
#include "VoxelLandSessionDescriptorActor.generated.h"

UCLASS(NotPlaceable, Transient)
class VOXELLANDNETWORK_API AVoxelLandSessionDescriptorActor final : public AActor
{
	GENERATED_BODY()

public:
	AVoxelLandSessionDescriptorActor();

	void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	bool Publish(FVoxelLandDescriptorEnvelope&& Envelope);

protected:
	void PostInitializeComponents() override;
	void BeginPlay() override;
	void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	friend class UVoxelLandSessionSubsystem;

	UFUNCTION()
	void OnRep_Descriptor();

	UPROPERTY(ReplicatedUsing = OnRep_Descriptor)
	FVoxelLandDescriptorEnvelope Descriptor;
};
