#pragma once

#include "CoreMinimal.h"
#include "Battle/Camera/BattleCameraPreset.h"
#include "Battle/Encounter/BattleEncounterDefinition.h"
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
enum class EGajiBloomKind : uint8;

UCLASS(BlueprintType)
class PROJECT_TAL_API UBattlePresentation : public UObject
{
	GENERATED_BODY()

public:
	UBattlePresentation();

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

	// Encounter 자산의 OverallCamera를 즉시 적용하고, FocusCameras 배열을 포커스 전환에 쓰려고 캐시한다. Encounter가 없으면 실패한다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool AttachCamera(ABattleCameraActor* InCamera, UBattleEncounterDefinition* InEncounter);

	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void HighlightSelection(const FBattleTargetSelection& Selection);
	// 주 부위 강조 + 같은 유닛의 범위 부위 강조(전체 공격). 범위가 비면 HighlightSelection과 같다.
	void HighlightTargetRange(const FBattleTargetSelection& Selection, const TArray<FName>& RangePartIds);

	// 아군 차례 시작 뒤 호출한다. 카메라는 움직이지 않는다. 머리 위 표식을 그 아군으로 옮기고,
	// 행동 재생이 남아 있지 않으면 포커스를 풀고 HUD 입력을 연다(남아 있으면 재생이 끝날 때 연다).
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool BeginTurnView(FGuid AllyUnitInstanceId);

	// 카메라를 그 적의 포커스 구도(Encounter.FocusCameras[Enemy.SlotIndex])로 보간 전환한다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	bool FocusEnemy(FGuid EnemyId);

	// 적 포커스를 풀고 전체 구도로 돌아간다.
	UFUNCTION(BlueprintCallable, Category = "Battle Presentation")
	void ReleaseFocus();

	UFUNCTION(BlueprintPure, Category = "Battle Presentation")
	FGuid GetFocusedUnitId() const { return FocusedUnitId; }

	// 전투 카메라가 구도 사이를 보간 이동 중인가(ABattleCameraActor::IsMoving).
	bool IsCameraMoving() const;
	// From 적의 슬롯에서 Encounter.EnemyLinks 방향 연결을 따라 살아 있는 적을 찾는다. 없으면 무효 GUID.
	FGuid ResolveEnemyByDirection(const FGuid& From, EPartMoveDirection Direction) const;
	// 살아 있는 적 중 슬롯 번호가 가장 작은 적. 없으면 무효 GUID.
	FGuid FindFirstLivingEnemy() const;
	// 현재 차례 표시 대상 유닛(BeginTurnView가 SetTurnMarker(true)를 건 View). 없으면 무효 GUID.
	FGuid GetTurnMarkerUnitId() const;
	// 유닛 스프라이트 위 끝·가운데 월드 위치(ABattleUnitViewActor::GetSpriteTopLocation).
	bool GetUnitTopLocation(const FGuid& UnitInstanceId, FVector& OutLocation) const;
	// 구도 1(OverallCamera) 화면 왼쪽→오른쪽으로 안정 정렬한다. 키 = View 위치 · 구도 1 오른쪽 방향.
	// 구도 값이 없으면 그대로 두고, View가 없는 유닛은 들어온 순서대로 뒤에 둔다.
	void SortUnitsLeftToRight(TArray<FGuid>& UnitIds) const;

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
	FDelegateHandle GajiBloomHandle;
	// 가지 꽃 보정 명중 연출(임시값, TASK-53). 조정은 생성자 기본값을 고치고 다시 빌드한다.
	UPROPERTY()
	FGajiBloomCue FocusBloomCue;
	UPROPERTY()
	FGajiBloomCue SwitchBloomCue;
	// 같은 행동의 n번째(0부터) 연출은 n × 이 값(초) 뒤에 재생한다. 0 이하면 모두 즉시.
	UPROPERTY()
	float GajiBloomCueInterval = 0.15f;
	// 반복형 이펙트를 켜 두는 시간(초). 끈 뒤 남은 입자는 수명대로 사라진다.
	UPROPERTY()
	float GajiBloomEffectSeconds = 0.25f;
	int32 GajiBloomCueIndex = 0;
	bool bReady = false;
	bool bBattleEnded = false;
	bool bShuttingDown = false;
	TWeakObjectPtr<ABattleCameraActor> Camera;
	FGuid FocusedUnitId;
	FGuid TurnAllyId;
	FBattleTargetSelection HighlightedSelection;
	TArray<FName> HighlightedRangeParts;
	// 행동 재생(공격자 Action + 같은 행동의 피격 Hit) 대기 목록. 비면 포커스를 풀고 HUD 입력을 연다.
	TArray<TPair<TWeakObjectPtr<ABattleUnitViewActor>, FDelegateHandle>> PendingPlaybacks;
	bool bActionPlaying = false;
	bool bAddingPlayback = false;
	// 새 행동·종료 때 올린다. 이전 행동의 늦은 재생 종료 알림을 버린다.
	uint64 FocusRevision = 0;
	// Encounter에서 받아온 포커스 구도 캐시. 적 슬롯 번호별 Camera State(배열 길이 = EnemyVisuals.Num()).
	TArray<FBattleCameraState> FocusCameras;
	FBattleCameraState OverallCamera;
	bool bCameraStatesValid = false;
	// Encounter에서 받아온 적 슬롯 번호별 방향 연결 캐시(비면 방향 연결 없음).
	TArray<FBattleEnemyLinks> EnemyLinks;
	// 적 슬롯 번호 → 그 슬롯 적의 Runtime(사망 포함). 없는 번호는 nullptr.
	TArray<const FBattleUnitRuntime*> GetEnemiesBySlot() const;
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
	void HandleGajiBloomHit(FGuid UnitInstanceId, FName PartId, EGajiBloomKind Kind);
	// View·Runtime을 읽지 않는다. 지연 재생 시점에 Presentation이 Shutdown됐어도 그대로 재생한다.
	void PlayGajiBloomCueNow(const FGajiBloomCue& Cue, const FVector& Location, FName PartId, EGajiBloomKind Kind,
		int32 Index, UWorld* World);

	UFUNCTION()
	void HandleViewDestroyed(AActor* DestroyedActor);

#if WITH_DEV_AUTOMATION_TESTS
	// 실제 재생 함수에 들어온 연출 (부위, 꽃 종류, 행동 안 순번).
	TArray<TTuple<FName, EGajiBloomKind, int32>> PlayedGajiBloomCues;
	friend class FBattlePresentationTest;
	friend class FBattleTargetingFlowTest;
	friend class FBattleGajiBloomCueTest;
	friend class FBattleUnitNavigationTest;
	friend class FBattleHitViewTest;
	friend class FBattleHitOrderTest;
#endif
};
