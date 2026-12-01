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

	// 아군 차례 시작 뒤 호출한다. 카메라를 그 아군의 백뷰로 옮기고, 도착하면 HUD 입력을 연다.
	// 행동 재생 중이면 재생이 끝난 뒤 이동한다. 아군 Actor는 움직이지 않는다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool BeginTurnView(FGuid AllyUnitInstanceId);

	// 대상 포커스를 풀고 현재 차례 구도로 돌아간다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void ReturnToTurnView() { RestoreCamera(); }

	// OnlyUnitId가 유효하면 그 적만 검사한다(다른 적에 가려져도 선택 적의 부위를 고를 수 있게).
	bool TraceEnemyPart(const FVector& Start, const FVector& End, FBattleTargetSelection& OutSelection,
		const FGuid& OnlyUnitId = FGuid()) const;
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
	FDelegateHandle CameraMoveHandle;
	bool bTurnViewPending = false;
	uint64 TurnRevision = 0;
	FBox TurnBounds = FBox(ForceInit);
	FVector TurnAllyFocus = FVector::ZeroVector;
	// 전투 방향(아군 대열 중심 → 적 대열 중심, 수평). 첫 차례에 한 번 정해 전투 내내 고정한다.
	FVector BattleForward = FVector::ZeroVector;
	void ClearActionCameraBinding();
	void RestoreCamera();
	void BindCamera(ABattleCameraActor* InCamera);
	void HandleCameraMoveFinished();
	void FinishTurnView();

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
	friend class FBattleTurnBackViewTest;
#endif
};
