#pragma once

#include "CoreMinimal.h"
#include "Admission/VoxelLandAdmissionStatus.h"
#include "Configuration/VoxelLandMapBinding.h"
#include "Data/World/Initialization/VoxelLandWorldDescriptor.h"
#include "Protocol/VoxelLandDescriptorEnvelope.h"
#include "Protocol/VoxelLandSpawnTicket.h"
#include "Session/VoxelLandSpawnReservation.h"
#include "Session/VoxelLandSessionStreamingStats.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelLandSessionSubsystem.generated.h"

class APawn;
class APlayerController;
class UVoxelLandTravelSubsystem;
class AVoxelLandJoinEndpoint;
class AVoxelLandSessionDescriptorActor;
class UNetConnection;
class AVoxelLandWorld;

DECLARE_MULTICAST_DELEGATE_OneParam(FVoxelLandAdmissionChanged, const FVoxelLandAdmissionStatus&);

UCLASS()
class VOXELLANDNETWORK_API UVoxelLandSessionSubsystem final : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void OnWorldBeginPlay(UWorld& InWorld) override;
	void OnWorldEndPlay(UWorld& InWorld) override;
	void Deinitialize() override;
	void Tick(float DeltaTime) override;
	bool IsTickable() const override;
	TStatId GetStatId() const override;

	bool RequiresAdmission() const;
	// Bound maps are considered entered only after successful possession.
	bool CanEnterWorld(const APlayerController* Controller) const;
	[[nodiscard]] bool RequestSpawn(APlayerController& Controller, const FVoxelLandSpawnProbe& Probe);
	[[nodiscard]] bool HasPendingSpawn(const APlayerController& Controller) const;
	[[nodiscard]] FVoxelLandAdmissionStatus GetSpawnStatus(const APlayerController& Controller) const;
	[[nodiscard]] bool TryBeginSpawn(APlayerController& Controller, FTransform& OutTransform);
	[[nodiscard]] bool CanFinishSpawn(const APlayerController& Controller) const;
	// A null or incompatible pawn rolls the permit back and retains the startup lease for retry.
	[[nodiscard]] bool FinishSpawn(APlayerController& Controller, APawn* SpawnedPawn);
	void CancelSpawn(APlayerController& Controller);
	bool RetryPreparation();
	const FVoxelLandAdmissionStatus& GetAdmissionStatus() const { return AdmissionStatus; }
	FVoxelLandAdmissionChanged& OnAdmissionChanged() { return AdmissionChanged; }
	AVoxelLandWorld* GetTerrainWorld() const { return TerrainWorld.Get(); }
	TOptional<FVoxelLandWorldDescriptor> GetPreparedDescriptor() const;
	bool IsRemotePreparationVerified(const APlayerController* Controller) const;
	// Game-thread snapshot of the prepared terrain and current admission leases.
	[[nodiscard]] bool GetStreamingStats(FVoxelLandSessionStreamingStats& Out) const;
	[[nodiscard]] bool GetPlayerLiveDemand(
		const APlayerController& Controller, FIntVector& OutCenter, int32& OutKeys) const;
	bool RestartAuthorityGeneration();

	void ReceiveDescriptor(AVoxelLandSessionDescriptorActor& Source, const FVoxelLandDescriptorEnvelope& Envelope);
	void ReceiveTicket(AVoxelLandJoinEndpoint& Source, const FVoxelLandSpawnTicket& Ticket);
	void RetireClientDescriptor(const AVoxelLandSessionDescriptorActor& Source);
	void RetireClientEndpoint(const AVoxelLandJoinEndpoint& Source);
	void AcceptPreparation(AVoxelLandJoinEndpoint& Source, const FVoxelLandSpawnTicket& Ticket,
		const FVoxelLandGenerationEvidence& Evidence);

protected:
	bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	friend class UVoxelLandTravelSubsystem;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FVoxelLandDescriptorReplacementTest;
	friend class FVoxelLandSpawnAdmissionCommand;
#endif

	void Activate(UWorld& World);
	UVoxelLandTravelSubsystem* GetTravelCoordinator() const;
	bool IsTravelBlocked() const;
	void RetireForTravel(EVoxelLandAdmissionCode Code, FString Message);
	void ReplayTravelTransport(UWorld& World);
	void StopSession();
	void StopTerrain();
	void AdvanceDriver(UWorld& World);
	void StartAuthority(UWorld& World);
	void StartClient(UWorld& World);
	void PrepareTerrain(UWorld& World, const FString& RecipeId, FIntVector StartupChunk,
		const FVoxelLandWorldDescriptor* RemoteDescriptor);
	bool PublishAuthorityDescriptor(UWorld& World, const FVoxelLandWorldDescriptor& Descriptor);
	void AdvanceAuthorityTransport(UWorld& World);
	void IssueRemoteTicket(UWorld& World, APlayerController& Controller, const FVoxelLandWorldDescriptor& Descriptor);
	void StopTransport();
	void RetireAuthorityEndpoint(const APlayerController& Controller);
	void AdvanceSpawnReservations(UWorld& World);
	void UpdatePlayerLiveDemand(const APlayerController& Controller);
	void CollectPlayerStreamingStats(FVoxelLandSessionStreamingStats& Stats) const;
	void PublishStreamingCounters() const;
	void RecordAdmissionOutcome(EVoxelLandAdmissionCode Code);
	void AdvanceClientSpawnReadiness();
	void RejectClientSpawn(EVoxelLandAdmissionCode Code, FString Message);
	void StopSpawnReservations();
	void CloseSpawnReservation(FVoxelLandSpawnReservation& Reservation, EVoxelLandAdmissionCode Code, FString Message);
	void ReleaseSpawnLeases(FVoxelLandSpawnReservation& Reservation);
	void PrepareSpawnFootprint(const APlayerController& Controller);
	void ResetClientPreparation();
	bool IsClientTransportSource(const AActor& Source, bool bMayRetrySpawn = false) const;
	static UNetConnection* GetLiveRemoteConnection(const APlayerController& Controller, const UWorld& World);
	void SetStatus(EVoxelLandAdmissionCode Code, FString Message = {}, uint32 Detail = 0);
	bool IsCurrent(uint64 Serial) const;

	UFUNCTION()
	void HandleInitializationFinished(bool bSuccess);

	UPROPERTY(Transient)
	TObjectPtr<AVoxelLandWorld> TerrainWorld;

	TOptional<FVoxelLandMapBinding> MapBinding;
	TOptional<FVoxelLandWorldDescriptor> ClientDescriptor;
	TOptional<FVoxelLandSpawnTicket> ClientTicket;
	TOptional<FVoxelLandSpawnTicket> LastClientTicket;
	static constexpr int32 MaxSpawnReservations = 4;
	using FSpawnReservationMap = TMap<TWeakObjectPtr<const APlayerController>, FVoxelLandSpawnReservation>;
	FSpawnReservationMap SpawnReservations;
	FGuid ClientStartupLease;
	FVoxelLandDescriptorEnvelope ClientEnvelope;
	TWeakObjectPtr<AVoxelLandSessionDescriptorActor> DescriptorActor;
	TWeakObjectPtr<AVoxelLandSessionDescriptorActor> ClientDescriptorReplacement;
	TWeakObjectPtr<AVoxelLandJoinEndpoint> ClientEndpoint;
	TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<AVoxelLandJoinEndpoint>> AuthorityEndpoints;
	TSet<TWeakObjectPtr<AVoxelLandJoinEndpoint>> VerifiedEndpoints;
	TMap<TWeakObjectPtr<AVoxelLandJoinEndpoint>, TWeakObjectPtr<UNetConnection>> EndpointConnections;
	FGuid AuthorityWorldInstanceId;
	uint64 AuthorityGeneration = 0;
	uint64 AuthorityTicketRevision = 0;
	int64 RetargetRefusals = 0;
	int64 RetargetRetries = 0;
	int64 SpawnCapacityRejections = 0;
	int64 JoinTimeouts = 0;
	FGuid SeenClientWorldInstanceId;
	uint64 SeenClientGeneration = 0;
	float StartupTimeout = 30.0f;
	double NextEndpointScan = 0.0;
	bool bUsesIris = false;
	FVoxelLandAdmissionStatus AdmissionStatus;
	FVoxelLandAdmissionChanged AdmissionChanged;
	double StartupDeadline = 0.0;
	uint64 ActivationSerial = 0;
	bool bSessionActive = false;
	bool bWarnedUnsupportedBackend = false;
};
