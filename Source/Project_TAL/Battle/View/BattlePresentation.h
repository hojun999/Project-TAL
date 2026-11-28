#pragma once

#include "CoreMinimal.h"
#include "Battle/Runtime/BattleRuntimeTypes.h"
#include "Battle/Runtime/BattleSessionTypes.h"
#include "Battle/Targeting/BattleTargetingController.h"
#include "BattlePresentationTypes.h"
#include "UObject/Object.h"
#include "BattlePresentation.generated.h"

class ABattleUnitViewActor;
class ABattleCameraActor;
class UBattleRuntime;
class UBattleHUDWidget;
class UBattleEncounterDefinition;
class UBattleCameraPreset;

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattlePresentation : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation", meta = (WorldContext = "WorldContextObject"))
	bool Initialize(UObject* WorldContextObject, UBattleRuntime* InRuntime,
		const TArray<FBattleUnitViewSpawnRequest>& SpawnRequests, FBattlePresentationInitResult& OutResult);
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation", meta = (WorldContext = "WorldContextObject"))
	bool InitializeEncounter(UObject* WorldContextObject, UBattleRuntime* InRuntime,
		const TArray<FBattleUnitViewSpawnRequest>& SpawnRequests, UBattleEncounterDefinition* Encounter,
		FBattlePresentationInitResult& OutResult);

	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void Shutdown();

	UFUNCTION(BlueprintPure, Category = "Battle Presentation")
	bool IsReady() const { return bReady; }

	UFUNCTION(BlueprintPure, Category = "Battle Presentation")
	ABattleUnitViewActor* GetUnitView(const FGuid& UnitInstanceId) const;

	UFUNCTION(BlueprintPure, Category = "Battle Presentation")
	bool GetUnitFocusTransform(const FGuid& UnitInstanceId, FTransform& OutWorldTransform) const;

	UFUNCTION(BlueprintPure, Category = "Battle Presentation")
	bool GetPartFocusTransform(const FGuid& UnitInstanceId, FName PartId, FTransform& OutWorldTransform) const;

	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool AttachCamera(ABattleCameraActor* InCamera, float AspectRatio, float HUDHeightFraction);
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool AttachCameraPreset(ABattleCameraActor* InCamera, UBattleCameraPreset* Preset, float AspectRatio, float HUDHeightFraction);

	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void FocusSelection(const FBattleTargetSelection& Selection);

	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void HighlightSelection(const FBattleTargetSelection& Selection);

	bool TraceEnemyPart(const FVector& Start, const FVector& End, FBattleTargetSelection& OutSelection) const;
	void SetDamageHUD(UBattleHUDWidget* InHUD);

private:
	bool InitializeInternal(UObject* WorldContextObject, UBattleRuntime* InRuntime,
		const TArray<FBattleUnitViewSpawnRequest>& SpawnRequests, const UBattleEncounterDefinition* Encounter,
		FBattlePresentationInitResult& OutResult);
	UPROPERTY(Transient)
	TObjectPtr<UBattleRuntime> Runtime;

	TMap<FGuid, TWeakObjectPtr<ABattleUnitViewActor>> Registry;
	TMap<FGuid, FDelegateHandle> PendingDeaths;
	FDelegateHandle ActionPreparedHandle;
	FDelegateHandle HitHandle;
	FDelegateHandle DamageHandle;
	TWeakObjectPtr<UBattleHUDWidget> DamageHUD;
	FDelegateHandle PartStateHandle;
	FDelegateHandle DeathHandle;
	FDelegateHandle BattleEndedHandle;
	bool bReady = false;
	bool bBattleEnded = false;
	bool bShuttingDown = false;
	TWeakObjectPtr<ABattleCameraActor> Camera;
	TWeakObjectPtr<ABattleUnitViewActor> PendingActionView;
	FDelegateHandle ActionFinishedHandle;
	FGuid FocusedUnitId;
	FBattleTargetSelection HighlightedSelection;
	uint64 FocusRevision = 0;
	void ClearActionCameraBinding();
	void RestoreCamera();

	void BindRuntime();
	void UnbindRuntime();
	void HandleActionPrepared(FGuid UnitInstanceId, FGuid TargetUnitInstanceId, FName TargetPartId);
	void HandleUnitHit(FGuid UnitInstanceId, FName PartId);
	void HandleDamageReported(FGuid UnitInstanceId, FName PartId, int32 Amount, EBattleDamageKind Kind);
	void HandlePartStateChanged(FGuid UnitInstanceId, FName PartId, EPartState State);
	void HandleUnitDied(FGuid UnitInstanceId);
	void HandleBattleEnded(EBattleResult Result);
	void HandleDeathFinished(FGuid UnitInstanceId, bool bCompleted);
	void CleanupView(FGuid UnitInstanceId);

	UFUNCTION()
	void HandleViewDestroyed(AActor* DestroyedActor);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FBattlePresentationTest;
#endif
};
