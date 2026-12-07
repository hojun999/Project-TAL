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

	// 살아 있는 유닛마다 그림·진영·아군 머리 위 표식을 넘겨 화면 채움 고정 화면을 한 번 계산한다. 이후 사망해도 다시 계산하지 않는다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool AttachCamera(ABattleCameraActor* InCamera, float AspectRatio, float HUDHeightFraction);

	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void HighlightSelection(const FBattleTargetSelection& Selection);

	// 아군 차례 시작 뒤 호출한다. 카메라는 움직이지 않는다. 머리 위 표식을 그 아군으로 옮기고,
	// 행동 재생이 남아 있지 않으면 포커스를 풀고 HUD 입력을 연다(남아 있으면 재생이 끝날 때 연다).
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool BeginTurnView(FGuid AllyUnitInstanceId);

	// 카메라를 제자리에서 돌려 살아 있는 적을 FocusScreenPoint에 둔다. 현재 차례 아군이 화면 밖으로 나가지 않게 보호한다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool FocusEnemy(FGuid EnemyId);

	// 적 포커스를 풀고 고정 화면 회전으로 돌아간다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void ReleaseFocus();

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
	FGuid FocusedUnitId;
	FGuid TurnAllyId;
	FBattleTargetSelection HighlightedSelection;
	// 행동 재생(공격자 Action + 같은 행동의 피격 Hit) 대기 목록. 비면 포커스를 풀고 HUD 입력을 연다.
	TArray<TPair<TWeakObjectPtr<ABattleUnitViewActor>, FDelegateHandle>> PendingPlaybacks;
	bool bActionPlaying = false;
	bool bAddingPlayback = false;
	// 새 행동·종료 때 올린다. 이전 행동의 늦은 재생 종료 알림을 버린다.
	uint64 FocusRevision = 0;
	// 전투 방향(아군 대열 중심 → 적 대열 중심, 수평). 카메라 연결 때(없으면 첫 차례에) 정해 전투 내내 고정한다.
	FVector BattleForward = FVector::ZeroVector;
	bool ComputeBattleForward();
	void ClearPendingPlaybacks();
	void TrackPlayback(ABattleUnitViewActor* View);
	void RemovePendingView(const ABattleUnitViewActor* View);
	void FinishPlaybacksIfDone();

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
	friend class FBattleFixedViewTest;
	friend class FBattleFocusScreenPointTest;
	friend class FBattleTargetingFlowTest;
#endif
};
