#pragma once

#include "Admission/VoxelLandAdmissionStatus.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "Travel/VoxelLandTravelFailureContext.h"
#include "Travel/VoxelLandTravelRecord.h"
#include "VoxelLandTravelSubsystem.generated.h"

class AGameModeBase;
class UVoxelLandSessionSubsystem;
struct FVoxelLandMapBinding;

DECLARE_MULTICAST_DELEGATE_OneParam(FVoxelLandTravelStatusChanged, const FVoxelLandAdmissionStatus&);

UCLASS()
class VOXELLANDNETWORK_API UVoxelLandTravelSubsystem final
	: public UGameInstanceSubsystem
	, public FTickableGameObject
{
	GENERATED_BODY()

public:
	void Initialize(FSubsystemCollectionBase& Collection) override;
	void Deinitialize() override;
	void Tick(float DeltaSeconds) override;
	bool IsTickable() const override;
	bool IsTickableWhenPaused() const override { return true; }
	UWorld* GetTickableGameObjectWorld() const override;
	TStatId GetStatId() const override;

	[[nodiscard]] bool RequestTravel(UWorld& Source, const FString& DestinationPackage, EVoxelLandTravelMode Mode);
	// A failed client requires a new started world and an initialized Iris driver from a fresh connection.
	[[nodiscard]] bool ResetFailedTravel(UWorld& World);
	[[nodiscard]] bool IsSpawnBlocked(const UWorld& World) const;
	const FVoxelLandAdmissionStatus& GetTravelStatus() const { return Status; }
	FVoxelLandTravelStatusChanged& OnTravelStatusChanged() { return StatusChanged; }
	const FGuid& GetAuthoritySessionId() const { return AuthoritySessionId; }

private:
	friend class UVoxelLandSessionSubsystem;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FVoxelLandTravelLifecycleTest;
#endif

	bool PrepareServerTravel(
		UWorld& Source, AGameModeBase* GameMode, EVoxelLandTravelMode Mode, FString& URL, FString& OutError) const;
	bool CommitTravel(
		UWorld& Source, UVoxelLandSessionSubsystem& Session, FVoxelLandTravelRecord&& Record, const FString& URL);
	bool ClaimDestination(const UWorld& World, const FVoxelLandMapBinding& Binding);
	void NotifyTerrainStatus(UVoxelLandSessionSubsystem& Session, EVoxelLandAdmissionCode Code, const FString& Message);
	bool AllocateGeneration(const UWorld& World, uint64& OutGeneration);
	bool IsDestination(const UWorld& World) const;
	bool IsOwnWorld(const UWorld& World) const;
	void HandleSeamlessTravelStart(UWorld* World, const FString& DestinationPackage);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error);
	static float GetTravelTimeout();
	static bool HasEngineTravel(const UWorld& World);
	void FailCommittedTravel(FString Error);
	bool BeginRecovery(UWorld& World, UVoxelLandSessionSubsystem& Session, FString Reason);
	void NotifyRecoveryStatus(const UWorld& World, EVoxelLandAdmissionCode Code, const FString& Message);
	void SetTravelStatus(EVoxelLandAdmissionCode Code, FString Message, const FString& RecipeId = FString());

	TOptional<FVoxelLandTravelRecord> Pending;
	FObjectKey ClaimedDestination;
	FObjectKey RecoveringWorld;
	FVoxelLandTravelFailureContext FailedContext;
	FGuid AuthoritySessionId;
	uint64 AuthorityGeneration = 0;
	FDelegateHandle TravelFailureHandle;
	FDelegateHandle SeamlessTravelStartHandle;
	FVoxelLandAdmissionStatus Status;
	FVoxelLandTravelStatusChanged StatusChanged;
	bool bIsPreflighting = false;
	bool bHasFailedTravelGate = false;
};
